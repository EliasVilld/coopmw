#include "LuaHooks.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <chrono>
#include <cmath>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <components/esm3/loadbsgn.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/lua/activescript.hpp>
#include <components/lua/scriptscontainer.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/dialoguemanager.hpp"
#include "../mwbase/environment.hpp"
#include "../mwbase/journal.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/npcstats.hpp"
#include "../mwmechanics/spells.hpp"
#include "../mwscript/locals.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/containerstore.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/player.hpp"
#include "../mwworld/ptr.hpp"
#include "../mwworld/worldmodel.hpp"

#include "ActorList.hpp"
#include "Cell.hpp"
#include "CellController.hpp"
#include "GuiController.hpp"
#include "LocalPlayer.hpp"
#include "NetId.hpp"
#include "Main.hpp"
#include "Networking.hpp"
#include "ObjectList.hpp"
#include "PlayerRegistry.hpp"
#include "Worldstate.hpp"

namespace
{
    constexpr const char* sLuaOrigin = "OpenMW Lua";

    // Static initialization runs on the main thread, before the Lua worker exists
    const std::thread::id sMainThread = std::this_thread::get_id();
    std::mutex sLuaThreadSendsMutex;
    std::vector<std::function<void()>> sLuaThreadSends;

    bool isOnline()
    {
        return mwmp::Main::isConnected() && mwmp::Main::get().getLocalPlayer()->isLoggedIn();
    }

    // One warning per kind of write (a mod writing every frame does not flood the log)
    std::set<std::string> sWarned; // cleared by reset()

    void warnOnce(const std::string& what)
    {
        if (sWarned.insert(what).second)
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Lua: %s", what.c_str());
    }

    mwmp::LuaHooks::Origin sOrigin = mwmp::LuaHooks::Autonomous;

    // Author of a Lua write: its source (CHANGE_SOURCE) and, for a mod, its content file
    struct LuaWriter
    {
        uint8_t source = mwmp::CHANGE_LUA_UNKNOWN;
        std::string file;
    };

    // Read on the Lua thread, written on the main thread at the connection and with the server's settings
    std::mutex sModRulesMutex;
    std::map<std::string, mwmp::LuaHooks::LuaModScript> sModScripts;
    std::map<std::string, std::string, std::less<>> sActionRules;
    std::set<std::string> sRefusalsTold; // "<file>|<category>", cleared by setModScripts
    int sForcedSource = -1;

    // Author of the delayed action running on this thread (bindOrigin)
    thread_local std::optional<LuaWriter> sBoundWriter;

    LuaWriter currentWriter()
    {
        if (sBoundWriter)
            return *sBoundWriter;
        const LuaUtil::ActiveScript& active = LuaUtil::activeScript();
        if (active.mContainer == nullptr || active.mIndex < 0)
            return {};
        const std::string_view path = active.mContainer->activeScriptPath(active.mIndex).value();
        if (path.starts_with("scripts/omw/console/"))
            return {}; // code typed at the Lua console
        std::lock_guard<std::mutex> lock(sModRulesMutex);
        const auto it = sModScripts.find(std::string(path));
        if (it == sModScripts.end())
            return { mwmp::CHANGE_GAME, {} };
        return { it->second.required ? uint8_t(mwmp::CHANGE_REQUIRED_MOD) : uint8_t(mwmp::CHANGE_OTHER_MOD),
            it->second.file };
    }

    // Same rule as the server's (custom/cooprules.lua), for an identified mod
    bool isRefusedByRule(const char* category, const LuaWriter& writer)
    {
        if (writer.source != mwmp::CHANGE_REQUIRED_MOD && writer.source != mwmp::CHANGE_OTHER_MOD)
            return false;
        std::lock_guard<std::mutex> lock(sModRulesMutex);
        const auto it = sActionRules.find(category);
        if (it == sActionRules.end())
            return false;
        return it->second == "refused" || (it->second == "requiredMods" && writer.source == mwmp::CHANGE_OTHER_MOD);
    }

    std::string describeWriter(const LuaWriter& writer)
    {
        switch (writer.source)
        {
            case mwmp::CHANGE_GAME:
                return "OpenMW Lua (game)";
            case mwmp::CHANGE_REQUIRED_MOD:
                return "OpenMW Lua (required: " + writer.file + ")";
            case mwmp::CHANGE_OTHER_MOD:
                return "OpenMW Lua (other: " + writer.file + ")";
            default:
                return "OpenMW Lua";
        }
    }

    // True from the start and from the return to the server browser until the first journal packet
    bool sInitialJournalPending = true;
    bool sQuestUpdatesMuted = false;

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
        objectList->originClientScript
            = sForcedSource >= 0 ? std::string(sLuaOrigin) : describeWriter(currentWriter());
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
        if (container.getClass().isActor() && mwmp::PlayerRegistry::isDedicatedPlayer(container))
        {
            warnOnce("change to another player's inventory kept local");
            return false;
        }
        return true;
    }

    // Objects created by Lua on this client, kept until the server's echo of their placement or spawn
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

    // Stacks lowered by Lua since the last frame, shared by update()
    std::vector<ESM::RefNum> sReducedStacks;

    // The object leaves the server's world where it was (deletion in sourceCell) and comes back as a new placement
    // where it is now, with its current count: no 0.8.1 packet changes the count or the cell of a placed object (as a
    // pickup followed by a drop). The local copy gives way to the echo: kept, adopting it, when the server numbered it
    // and it stays in an active cell (the mod's handle stays valid); removed when it comes from a content file
    // (the echo of the deletion finds it by its reference number) or lies in a cell this client does not run
    void sendReplacement(const MWWorld::Ptr& ptr, const MWWorld::CellStore* sourceCell)
    {
        if (::mwmp::netId(ptr.getCellRef().getRefId()).find("$dynamic") != std::string::npos)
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

namespace
{
    bool isActiveCell(const MWWorld::CellStore* cell)
    {
        return cell != nullptr
            && mwmp::Main::get().getCellController()->isActiveWorldCell(cell->getCell()->getEsm3());
    }

    // Actor moved by Lua from a cell nobody holds here into an active cell: the move is applied here, sent to
    // the server (ID_ACTOR_CELL_CHANGE, 0.8.1 format; the other clients apply it when the server relays it,
    // Cell::readCellChange) and, under this client's authority, the actor becomes a LocalActor of its new cell
    void shareActorCellChange(const MWWorld::Ptr& actor, const MWWorld::CellStore* sourceCell)
    {
        mwmp::BaseActor baseActor;
        baseActor.refNum = actor.getCellRef().getMpRefNum();
        baseActor.mpNum = actor.getCellRef().getMpNum();
        baseActor.cell = actor.getCell()->getCell()->getEsm3();
        baseActor.position = actor.getRefData().getPosition();
        baseActor.isFollowerCellChange = false; // a cell loaded on the server only accepts it from its authority

        mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
        actorList->reset();
        actorList->cell = sourceCell->getCell()->getEsm3();
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Lua: ID_ACTOR_CELL_CHANGE sent for %s %i-%i, %s to %s",
            actor.getCellRef().getRefId().toDebugString().c_str(), baseActor.refNum, baseActor.mpNum,
            actorList->cell.getShortDescription().c_str(), baseActor.cell.getShortDescription().c_str());
        actorList->addCellChangeActor(baseActor);
        actorList->sendCellChangeActors();

        mwmp::CellController* cellController = mwmp::Main::get().getCellController();
        if (cellController->isLocalActor(actor) || !cellController->hasLocalAuthority(baseActor.cell))
            return;
        mwmp::Cell* cell = cellController->getCell(baseActor.cell);
        if (cell != nullptr)
            cell->initializeLocalActor(actor);
    }

    // A known actor (not a player) moved by Lua to another cell
    bool isSharedActorMove(const MWWorld::Ptr& ptr)
    {
        return ptr.getClass().isActor() && !isLocalOnly(ptr) && !mwmp::PlayerRegistry::isDedicatedPlayer(ptr)
            && ptr != MWMechanics::getPlayer() && isOnline();
    }
}

void mwmp::LuaHooks::objectTeleported(const MWWorld::Ptr& ptr, const MWWorld::CellStore* sourceCell)
{
    if (ptr.isEmpty() || !ptr.isInCell())
        return;
    // A known object leaving its cell is shared by whoever shares the cell it leaves
    const bool changesCell = !isLocalOnly(ptr) && sourceCell != nullptr && sourceCell != ptr.getCell();
    // An actor leaving a cell nobody holds here, into an active cell, is shared by the client that moved it
    if (changesCell && isSharedActorMove(ptr) && !isActiveCell(sourceCell))
    {
        if (isActiveCell(ptr.getCell()) && sOrigin != mwmp::LuaHooks::RemotePlayer)
            shareActorCellChange(ptr, sourceCell);
        return;
    }
    const Decision decision = decide(changesCell ? sourceCell : ptr.getCell(), "teleport");
    if (decision == Decision::KeepLocal)
        return;
    if (decision == Decision::Echo)
    {
        // Another client shares this write: a new object waits for its echo, which it adopts
        if (isLocalOnly(ptr))
            waitForEcho(ptr);
        return;
    }

    if (isLocalOnly(ptr))
    {
        // New object in the world: placement request to the server, which sends it back to everyone (sender included)
        // with its network number. Unlike PlaceAt in mwscript, the local object is kept and adopts the echo:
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
        return; // sent by its LocalActor (Cell::updateLocal), or requested by objectTeleporting
    else
        sendReplacement(ptr, sourceCell);
}

namespace
{
    // True when another client shares this write to a known object (autonomous logic without the cell
    // authority, or another player's action replayed here): nothing is applied before the server's echo
    bool isLeftToEcho(const MWWorld::Ptr& ptr, const char* what)
    {
        if (ptr.isEmpty() || !ptr.isInCell() || isLocalOnly(ptr))
            return false;
        if (decide(ptr.getCell(), what) != Decision::Echo)
            return false;
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Lua: %s of %s left to the client sharing it (server echo)",
            what, ptr.getCellRef().getRefId().toDebugString().c_str());
        return true;
    }

    // A change of a known object of the world refused by the rule "world" for the mod making it
    bool isWorldWriteRefused(const MWWorld::Ptr& ptr)
    {
        return !ptr.isEmpty() && ptr.isInCell() && !isLocalOnly(ptr) && mwmp::LuaHooks::luaWriteRefused("world");
    }
}

bool mwmp::LuaHooks::objectStateChanging(const MWWorld::Ptr& ptr, bool enabled)
{
    return !isLeftToEcho(ptr, enabled ? "enable" : "disable") && !isWorldWriteRefused(ptr);
}

bool mwmp::LuaHooks::objectScaleChanging(const MWWorld::Ptr& ptr)
{
    // The scale of another player stays local (objectScaled warns): only the server can change it
    if (!ptr.isEmpty() && ptr.getClass().isActor() && mwmp::PlayerRegistry::isDedicatedPlayer(ptr))
        return true;
    return !isLeftToEcho(ptr, "setScale") && !isWorldWriteRefused(ptr);
}

bool mwmp::LuaHooks::objectTeleporting(const MWWorld::Ptr& ptr, const MWWorld::CellStore* destCell)
{
    if (ptr.isEmpty() || !ptr.isInCell())
        return true;
    // A move within the cell
    if (ptr.getCell() == destCell)
        return !isLeftToEcho(ptr, "teleport");
    // A known actor (not a player) moved to another cell
    if (!isSharedActorMove(ptr))
        return true;
    const std::string from = ptr.getCell()->getCell()->getEsm3().getShortDescription();
    const std::string to = destCell->getCell()->getEsm3().getShortDescription();
    // Cell it leaves active here: its authority applies the move, which its LocalActor sends (Cell::updateLocal);
    // the other clients wait for the server's echo
    if (isActiveCell(ptr.getCell()))
    {
        if (isLeftToEcho(ptr, "teleport to another cell"))
            return false;
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Lua: teleport of %s from %s to %s applied (shared by its LocalActor)",
            ptr.getCellRef().getRefId().toDebugString().c_str(), from.c_str(), to.c_str());
        return true;
    }
    // It leaves a cell nobody holds here (Go Home!: back out of a house in the morning): the first client whose logic
    // does it shares it (the autonomous logic may differ from one client to the other: Go Home! learns that an NPC
    // went in from its own actor script, which runs where the NPC walks to its door), as 0.8.1 accepts a cell change
    // from a script for a cell not loaded on the server; a later same move from another client finds it done
    if (!isActiveCell(destCell))
    {
        // Nobody can share it: local, as in single player
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Lua: teleport of %s from %s to %s kept local (no active cell)",
            ptr.getCellRef().getRefId().toDebugString().c_str(), from.c_str(), to.c_str());
        return true;
    }
    if (sOrigin != mwmp::LuaHooks::RemotePlayer)
        return true; // applied, then shared by objectTeleported
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO,
        "Lua: teleport to another cell of %s left to the client sharing it (server echo)",
        ptr.getCellRef().getRefId().toDebugString().c_str());
    return false;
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
    if (ptr.getClass().isActor() && mwmp::PlayerRegistry::isDedicatedPlayer(ptr))
    {
        warnOnce("scale of another player kept local (only the server can change it)");
        return;
    }

    mwmp::ObjectList* objectList = newObjectList();
    objectList->addObjectScale(ptr, scale);
    objectList->sendObjectScale();
}

bool mwmp::LuaHooks::objectLockChanging(const MWWorld::Ptr& ptr, int level)
{
    if (ptr.isEmpty() || !ptr.isInCell() || isLocalOnly(ptr))
        return true;
    if (isWorldWriteRefused(ptr))
        return false;
    const Decision decision = decide(ptr.getCell(), "lock/unlock");
    if (decision == Decision::Send)
    {
        mwmp::ObjectList* objectList = newObjectList();
        objectList->addObjectLock(ptr, level);
        objectList->sendObjectLock();
    }
    return decision != Decision::Echo;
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
    return PlayerRegistry::isDedicatedPlayerObject(ptr);
}

bool mwmp::LuaHooks::isAwaitingServerEcho(const MWWorld::Ptr& ptr)
{
    return mwmp::Main::isConnected() && ptr.mRef->isDeleted();
}

bool mwmp::LuaHooks::isTimeChangeBlocked(const char* what)
{
    if (!mwmp::Main::isConnected())
        return false;
    warnOnce(std::string(what) + " ignored in multiplayer, time is set by the server");
    return true;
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
    if (actor.getClass().isActor() && mwmp::PlayerRegistry::isDedicatedPlayer(actor))
        return RemotePlayer;
    return Autonomous;
}

mwmp::LuaHooks::Origin mwmp::LuaHooks::originOfScripts(const MWWorld::Ptr& owner)
{
    // Only the local player has player scripts on this client (remote players have no Lua scripts)
    return !owner.isEmpty() && owner == MWMechanics::getPlayer() ? LocalPlayer : Autonomous;
}

bool mwmp::LuaHooks::refusesCrime(const MWWorld::Ptr& player)
{
    if (currentOrigin() != RemotePlayer)
        return false;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Crime of %s dropped: caused by another player, committed by its client",
        player.isEmpty() ? "-" : player.getCellRef().getRefId().toDebugString().c_str());
    return true;
}

mwmp::LuaHooks::Origin mwmp::LuaHooks::originOfSpell(const MWWorld::Ptr& caster, const MWWorld::Ptr& target)
{
    if (target.isEmpty() || target.getClass().isActor())
        return currentOrigin();
    return originOfActor(caster);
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
    return [origin = sOrigin, writer = currentWriter(), action = std::move(action)] {
        OriginScope scope(origin);
        std::optional<LuaWriter> previous = std::exchange(sBoundWriter, writer);
        action();
        sBoundWriter = std::move(previous);
    };
}

void mwmp::LuaHooks::reset()
{
    sPendingEchoes.clear();
    sReducedStacks.clear();
    sInitialJournalPending = true;
    sWarned.clear();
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
        // shared it (it would double the shared one): as before objects adopted their echo, the local copy goes
        warnOnce("object created without an echo from the server removed ("
            + ptr.getCellRef().getRefId().toDebugString() + ")");
        MWBase::Environment::get().getWorld()->deleteObject(ptr);
    }
}

void mwmp::LuaHooks::globalVariableSetting(std::string_view name, float value)
{
    if (!isOnline() || sOrigin == RemotePlayer)
        return;
    const MWBase::World* world = MWBase::Environment::get().getWorld();
    const std::string id = Misc::StringUtils::lowerCase(name);
    const char type = world->getGlobalVariableType(id);
    if (type != 'f' && type != 's' && type != 'l')
        return;
    if (!mwmp::Main::isValidPacketGlobal(id))
    {
        warnOnce("mwscript global " + id + " written by Lua kept local: the server does not synchronize it");
        return;
    }
    Worldstate* worldstate = mwmp::Main::get().getNetworking()->getWorldstate();
    if (type == 'f')
    {
        const float oldValue = world->getGlobalFloat(id);
        if (std::floor(oldValue) != std::floor(value))
            sendFromLua([worldstate, id, value, source = luaChangeSource()] {
                worldstate->changeSource = source;
                worldstate->sendClientGlobal(id, value);
                worldstate->changeSource = mwmp::CHANGE_GAME;
            });
        return;
    }
    const int newValue = static_cast<int>(value);
    if (world->getGlobalInt(id) != newValue)
        sendFromLua([worldstate, id, newValue, type, source = luaChangeSource()] {
            worldstate->changeSource = source;
            worldstate->sendClientGlobal(
                id, newValue, type == 's' ? mwmp::VARIABLE_TYPE::SHORT : mwmp::VARIABLE_TYPE::LONG);
            worldstate->changeSource = mwmp::CHANGE_GAME;
        });
}

mwmp::LuaHooks::LocalVariablesScope::LocalVariablesScope(const MWWorld::Ptr& ptr, const ESM::RefId& script)
{
    if (ptr.isEmpty() || !ptr.isInCell() || !isOnline() || !mwmp::Main::isValidPacketScript(script.getRefIdString()))
        return;
    if (!shouldShare(ptr.getCell(), "mwscript local variable write"))
        return;
    mPtr = ptr;
    mActive = true;
    const MWScript::Locals& locals = ptr.getRefData().getLocals();
    mShorts.assign(locals.mShorts.begin(), locals.mShorts.end());
    mLongs.assign(locals.mLongs.begin(), locals.mLongs.end());
    mFloats.assign(locals.mFloats.begin(), locals.mFloats.end());
}

mwmp::LuaHooks::LocalVariablesScope::~LocalVariablesScope()
{
    if (!mActive)
        return;
    // The changes are read now; the shared object list is filled and sent on the main thread
    struct Change
    {
        int index;
        int intValue;
        float floatValue;
        int type; // -1: float
    };
    std::vector<Change> changes;
    const MWScript::Locals& locals = mPtr.getRefData().getLocals();
    for (size_t i = 0; i < mShorts.size() && i < locals.mShorts.size(); ++i)
        if (locals.mShorts[i] != mShorts[i])
            changes.push_back({ static_cast<int>(i), locals.mShorts[i], 0.f, mwmp::VARIABLE_TYPE::SHORT });
    for (size_t i = 0; i < mLongs.size() && i < locals.mLongs.size(); ++i)
        if (locals.mLongs[i] != mLongs[i])
            changes.push_back({ static_cast<int>(i), locals.mLongs[i], 0.f, mwmp::VARIABLE_TYPE::LONG });
    for (size_t i = 0; i < mFloats.size() && i < locals.mFloats.size(); ++i)
        if (std::floor(locals.mFloats[i]) != std::floor(mFloats[i]))
            changes.push_back({ static_cast<int>(i), 0, locals.mFloats[i], -1 });
    if (changes.empty())
        return;
    sendFromLua([ptr = mPtr, changes = std::move(changes)] {
        mwmp::ObjectList* objectList = newObjectList();
        for (const Change& change : changes)
        {
            if (change.type < 0)
                objectList->addClientScriptLocal(ptr, change.index, change.floatValue);
            else
                objectList->addClientScriptLocal(
                    ptr, change.index, change.intValue, static_cast<mwmp::VARIABLE_TYPE>(change.type));
        }
        objectList->sendClientScriptLocal();
    });
}

namespace
{
    bool isLocalPlayerOnline(const MWWorld::Ptr& ptr)
    {
        if (!isOnline())
            return false;
        if (ptr != MWMechanics::getPlayer())
        {
            if (mwmp::PlayerRegistry::isDedicatedPlayer(ptr))
                warnOnce("progress of another player written by Lua kept local");
            return false;
        }
        return true;
    }
}

void mwmp::LuaHooks::journalIndexSet(const ESM::RefId& quest, int index)
{
    if (isOnline())
        sendFromLua([quest = quest.getRefIdString(), index] {
            mwmp::Main::get().getLocalPlayer()->sendJournalIndex(quest, index);
        });
}

void mwmp::LuaHooks::questFinishedSet()
{
    if (isOnline())
        warnOnce("quest finished flag written by Lua kept local: no 0.8.1 packet carries it");
}

void mwmp::LuaHooks::topicAdding(const ESM::RefId& topic)
{
    if (isOnline() && MWBase::Environment::get().getDialogueManager()->isNewTopic(topic))
        sendFromLua([topic = Misc::StringUtils::lowerCase(topic.getRefIdString())] {
            mwmp::Main::get().getLocalPlayer()->sendTopic(topic);
        });
}

mwmp::LuaHooks::JournalEntryScope::JournalEntryScope(const ESM::RefId& quest, int index, const MWWorld::Ptr& actor)
    : mQuest(quest)
    , mIndex(index)
    , mActor(actor.isEmpty() ? MWMechanics::getPlayer() : actor)
{
    mActive = isOnline() && !MWBase::Environment::get().getJournal()->hasEntry(quest, index);
}

mwmp::LuaHooks::JournalEntryScope::~JournalEntryScope()
{
    // Entry not added: invalid index (addEntry threw)
    if (mActive && MWBase::Environment::get().getJournal()->hasEntry(mQuest, mIndex))
        sendFromLua([quest = mQuest.getRefIdString(), index = mIndex, actor = mActor] {
            mwmp::Main::get().getLocalPlayer()->sendJournalEntry(quest, index, actor);
        });
}

mwmp::LuaHooks::FactionScope::FactionScope(const MWWorld::Ptr& ptr, const ESM::RefId& faction)
    : mFaction(faction)
{
    if (ptr.isEmpty() || !ptr.getClass().isNpc() || !isLocalPlayerOnline(ptr))
        return;
    mActive = true;
    const MWMechanics::NpcStats& stats = ptr.getClass().getNpcStats(ptr);
    mRank = stats.getFactionRank(faction);
    mExpelled = stats.getExpelled(faction);
    mReputation = stats.getFactionReputation(faction);
}

mwmp::LuaHooks::FactionScope::~FactionScope()
{
    if (!mActive)
        return;
    const MWWorld::Ptr player = MWMechanics::getPlayer();
    const MWMechanics::NpcStats& stats = player.getClass().getNpcStats(player);
    const std::string id = mFaction.getRefIdString();
    const int rank = stats.getFactionRank(mFaction);
    const bool expelled = stats.getExpelled(mFaction);
    const int reputation = stats.getFactionReputation(mFaction);
    const bool rankSent = rank != mRank && rank >= 0;
    const bool expelledSent = rank >= 0 && expelled != mExpelled;
    const bool reputationSent = reputation != mReputation;
    if (rank != mRank && rank < 0)
        warnOnce("faction left by Lua kept local: no 0.8.1 packet removes a faction");
    if (!rankSent && !expelledSent && !reputationSent)
        return;
    sendFromLua([=] {
        mwmp::LocalPlayer* localPlayer = mwmp::Main::get().getLocalPlayer();
        if (rankSent)
            localPlayer->sendFactionRank(id, rank);
        if (expelledSent)
            localPlayer->sendFactionExpulsionState(id, expelled);
        if (reputationSent)
            localPlayer->sendFactionReputation(id, reputation);
    });
}

mwmp::LuaHooks::SpellbookScope::SpellbookScope(const MWWorld::Ptr& ptr)
{
    if (ptr.isEmpty() || !ptr.getClass().isActor() || !isLocalPlayerOnline(ptr))
        return;
    mActive = true;
    for (const ESM::Spell* spell : ptr.getClass().getCreatureStats(ptr).getSpells())
        mSpells.push_back(spell->mId);
}

mwmp::LuaHooks::SpellbookScope::~SpellbookScope()
{
    if (!mActive)
        return;
    const MWWorld::Ptr player = MWMechanics::getPlayer();
    const MWMechanics::Spells& spells = player.getClass().getCreatureStats(player).getSpells();
    std::vector<std::pair<std::string, int>> changes;
    for (const ESM::Spell* spell : spells)
        if (std::find(mSpells.begin(), mSpells.end(), spell->mId) == mSpells.end())
            changes.emplace_back(spell->mId.getRefIdString(), mwmp::SpellbookChanges::ADD);
    for (const ESM::RefId& id : mSpells)
        if (!spells.hasSpell(id))
            changes.emplace_back(id.getRefIdString(), mwmp::SpellbookChanges::REMOVE);
    if (changes.empty())
        return;
    sendFromLua([changes = std::move(changes), source = luaChangeSource()] {
        mwmp::LocalPlayer* localPlayer = mwmp::Main::get().getLocalPlayer();
        localPlayer->changeSource = source;
        for (const auto& [id, action] : changes)
            localPlayer->sendSpellChange(id, action);
        localPlayer->changeSource = mwmp::CHANGE_GAME;
    });
}

mwmp::LuaHooks::InitialJournalScope::InitialJournalScope()
{
    if (!sInitialJournalPending)
        return;
    sInitialJournalPending = false;
    sQuestUpdatesMuted = true;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Initial journal: onQuestUpdate muted while it is loaded");
}

mwmp::LuaHooks::InitialJournalScope::~InitialJournalScope()
{
    sQuestUpdatesMuted = false;
}

bool mwmp::LuaHooks::questUpdatesMuted()
{
    return sQuestUpdatesMuted;
}

void mwmp::LuaHooks::sendFromLua(std::function<void()> send)
{
    if (std::this_thread::get_id() == sMainThread)
    {
        send();
        return;
    }
    std::lock_guard<std::mutex> lock(sLuaThreadSendsMutex);
    sLuaThreadSends.push_back(std::move(send));
}

void mwmp::LuaHooks::flushLuaThreadSends()
{
    std::vector<std::function<void()>> sends;
    {
        std::lock_guard<std::mutex> lock(sLuaThreadSendsMutex);
        if (sLuaThreadSends.empty())
            return;
        sends.swap(sLuaThreadSends);
    }
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Lua thread sends flushed on the main thread: %zu", sends.size());
    // Left the server in the meantime: nothing to send
    if (!isOnline())
        return;
    for (const std::function<void()>& send : sends)
        send();
}

namespace
{
    // Last Lua write of each kind of stat of the local player (StatKind), cleared by the packet that sends it; a write
    // older than the window (the value did not change, nothing was sent) no longer marks a later change of the game
    std::chrono::steady_clock::time_point sStatWrites[3];
    uint8_t sStatSources[3] = { mwmp::CHANGE_LUA_UNKNOWN, mwmp::CHANGE_LUA_UNKNOWN, mwmp::CHANGE_LUA_UNKNOWN };
    constexpr std::chrono::seconds sStatWriteWindow{ 2 };
    constexpr const char* sStatCategories[3] = { "stats", "stats", "level" };

    // Not applied: logged and told to the player once per mod and category (chat, on the main thread)
    bool refuseWrite(const char* category, const LuaWriter& writer)
    {
        if (sForcedSource >= 0 || !isRefusedByRule(category, writer))
            return false;
        bool tell = false;
        {
            std::lock_guard<std::mutex> lock(sModRulesMutex);
            tell = sRefusalsTold.insert(writer.file + "|" + category).second;
        }
        if (tell)
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[LuaRules] blocked mod=%s category=%s", writer.file.c_str(),
                category);
            std::string message = "#FF8C00The server does not let the mod " + writer.file + " change this ("
                + category + "): not applied.\n";
            mwmp::LuaHooks::sendFromLua([message]() mutable {
                mwmp::Main::get().getGuiController()->printChatMessage(message);
            });
        }
        return true;
    }
}

bool mwmp::LuaHooks::statWritten(const MWWorld::Ptr& actor, StatKind kind)
{
    if (!isOnline() || actor.isEmpty() || actor != MWMechanics::getPlayer())
        return true;
    const LuaWriter writer = currentWriter();
    if (refuseWrite(sStatCategories[static_cast<int>(kind)], writer))
        return false;
    sStatWrites[static_cast<int>(kind)] = std::chrono::steady_clock::now();
    sStatSources[static_cast<int>(kind)] = writer.source;
    return true;
}

uint8_t mwmp::LuaHooks::takeStatSource(StatKind kind)
{
    std::chrono::steady_clock::time_point& written = sStatWrites[static_cast<int>(kind)];
    if (written == std::chrono::steady_clock::time_point{})
        return mwmp::CHANGE_GAME;
    const bool recent = std::chrono::steady_clock::now() - written <= sStatWriteWindow;
    written = {};
    if (!recent)
        return mwmp::CHANGE_GAME;
    return sForcedSource >= 0 ? static_cast<uint8_t>(sForcedSource) : sStatSources[static_cast<int>(kind)];
}

uint8_t mwmp::LuaHooks::luaChangeSource()
{
    return sForcedSource >= 0 ? static_cast<uint8_t>(sForcedSource) : currentWriter().source;
}

void mwmp::LuaHooks::setChangeSourceForTest(int source)
{
    sForcedSource = source >= 0 && source <= mwmp::CHANGE_SOURCE_LAST ? source : -1;
}

void mwmp::LuaHooks::setModScripts(std::map<std::string, LuaModScript> scripts)
{
    std::lock_guard<std::mutex> lock(sModRulesMutex);
    sModScripts = std::move(scripts);
    sRefusalsTold.clear();
}

void mwmp::LuaHooks::setActionRules(const std::map<std::string, std::string>& gameSettings)
{
    std::lock_guard<std::mutex> lock(sModRulesMutex);
    sActionRules.clear();
    for (const auto& [name, value] : gameSettings)
        if (name.starts_with(ACTION_RULE_PREFIX))
            sActionRules[name.substr(ACTION_RULE_PREFIX.size())] = value;
}

bool mwmp::LuaHooks::luaWriteRefused(const char* category)
{
    return isOnline() && refuseWrite(category, currentWriter());
}

bool mwmp::LuaHooks::spellWriteRefused(const MWWorld::Ptr& actor, const ESM::Spell* spell, bool removed)
{
    if (!isOnline() || actor.isEmpty() || actor != MWMechanics::getPlayer())
        return false;
    const LuaWriter writer = currentWriter();
    if (!removed)
        return refuseWrite("acquired", writer);
    // Abilities given by the race and the birthsign of the player
    const MWWorld::ESMStore& store = *MWBase::Environment::get().getESMStore();
    std::vector<ESM::RefId> innate;
    if (const ESM::Race* race = store.get<ESM::Race>().search(actor.get<ESM::NPC>()->mBase->mRace))
        innate = race->mPowers.mList;
    if (const ESM::BirthSign* sign
        = store.get<ESM::BirthSign>().search(MWBase::Environment::get().getWorld()->getPlayer().getBirthSign()))
        innate.insert(innate.end(), sign->mPowers.mList.begin(), sign->mPowers.mList.end());
    const auto isInnate = [&innate](const ESM::RefId& id) {
        return std::find(innate.begin(), innate.end(), id) != innate.end();
    };
    bool removesInnate = spell != nullptr && isInnate(spell->mId);
    if (spell == nullptr)
        for (const ESM::Spell* known : actor.getClass().getCreatureStats(actor).getSpells())
            removesInnate = removesInnate || isInnate(known->mId);
    if (removesInnate && refuseWrite("innateRemoval", writer))
        return true;
    return (spell == nullptr || !removesInnate) && refuseWrite("acquired", writer);
}
