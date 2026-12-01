#include "Disposition.hpp"

#include <map>
#include <mutex>
#include <sstream>

#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/npcstats.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/scene.hpp"

#include "CoopChannel.hpp"
#include "LocalPlayer.hpp"
#include "Main.hpp"
#include "MechanicsHelper.hpp"
#include "PlayerList.hpp"

namespace
{
    // Guards known() and pending(): onChanged also runs on the Lua thread (T55, F3)
    std::mutex sMutex;

    // Values changed locally, sent by update() on the main thread; the last change of an NPC wins
    std::map<std::string, int>& pending()
    {
        static std::map<std::string, int> instance;
        return instance;
    }

    // Last value known per NPC key: received from the server, or sent by this client
    std::map<std::string, int>& known()
    {
        static std::map<std::string, int> instance;
        return instance;
    }

    bool isSyncedNpc(const MWWorld::Ptr& actor)
    {
        if (actor.isEmpty() || !actor.getClass().isNpc())
            return false;
        if (actor == MWBase::Environment::get().getWorld()->getPlayerPtr())
            return false;
        return !mwmp::PlayerList::isDedicatedPlayer(actor);
    }

    void setBase(const MWWorld::Ptr& actor, int value)
    {
        MWMechanics::NpcStats& stats = actor.getClass().getNpcStats(actor);
        if (stats.getBaseDisposition() != value)
            stats.setBaseDisposition(value);
    }

    // Applies a received value to the NPC if it is in an active cell
    void applyIfLoaded(const std::string& key, int value)
    {
        unsigned int refNum = 0;
        unsigned int mpNum = 0;
        char dash = 0;
        std::istringstream stream(key);
        if (!(stream >> refNum >> dash >> mpNum) || dash != '-')
            return;
        std::string refId;
        std::getline(stream >> std::ws, refId);
        if (refId.empty())
            return;

        for (MWWorld::CellStore* cellStore : MWBase::Environment::get().getWorldScene()->getActiveCells())
        {
            const MWWorld::Ptr ptr = cellStore->searchExact(refNum, mpNum, ESM::RefId::stringRefId(refId), true);
            if (!ptr.isEmpty() && isSyncedNpc(ptr))
            {
                setBase(ptr, value);
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[DISPOSITION] applied %d to loaded NPC %s", value, key.c_str());
                return;
            }
        }
    }

    void onReceived(const std::string&, const std::string& payload)
    {
        std::istringstream lines(payload);
        std::string line;
        while (std::getline(lines, line))
        {
            const size_t tab = line.find('\t');
            if (tab == std::string::npos)
                continue;
            const std::string key = line.substr(0, tab);
            int value = 0;
            try
            {
                value = std::stoi(line.substr(tab + 1));
            }
            catch (const std::exception&)
            {
                continue;
            }
            {
                std::lock_guard<std::mutex> lock(sMutex);
                known()[key] = value;
            }
            applyIfLoaded(key, value);
        }
    }

    const bool registered = [] {
        mwmp::CoopChannel::addListener(mwmp::Disposition::Channel, onReceived);
        return true;
    }();
}

std::string mwmp::Disposition::keyOf(const MWWorld::Ptr& actor)
{
    if (!isSyncedNpc(actor))
        return {};
    const MWWorld::CellRef& ref = actor.getCellRef();
    return std::to_string(ref.getMpRefNum()) + "-" + std::to_string(ref.getMpNum()) + " "
        + MechanicsHelper::netId(ref.getRefId());
}

std::optional<int> mwmp::Disposition::knownValue(const std::string& key)
{
    std::lock_guard<std::mutex> lock(sMutex);
    const auto it = known().find(key);
    if (it == known().end())
        return std::nullopt;
    return it->second;
}

void mwmp::Disposition::onChanged(const MWWorld::Ptr& actor)
{
    if (!Main::isConnected())
        return;
    const std::string key = keyOf(actor);
    if (key.empty())
        return;
    const int value = actor.getClass().getNpcStats(actor).getBaseDisposition();
    std::lock_guard<std::mutex> lock(sMutex);
    pending()[key] = value; // sent from the main thread, like openmw.coop requests (T55, F3)
}

namespace
{
    bool sRequested = false; // dispositions asked to the current server
}

void mwmp::Disposition::update()
{
    if (!Main::get().getLocalPlayer()->isLoggedIn())
        return;
    if (!sRequested)
        sRequested = CoopChannel::send(Channel, "?");

    std::map<std::string, int> changes;
    {
        std::lock_guard<std::mutex> lock(sMutex);
        changes.swap(pending());
    }
    for (const auto& [key, value] : changes)
    {
        {
            std::lock_guard<std::mutex> lock(sMutex);
            const auto it = known().find(key);
            if (it != known().end() && it->second == value)
                continue;
        }
        if (CoopChannel::send(Channel, key + "	" + std::to_string(value)))
        {
            std::lock_guard<std::mutex> lock(sMutex);
            known()[key] = value;
        }
    }
}

void mwmp::Disposition::reset()
{
    std::lock_guard<std::mutex> lock(sMutex);
    sRequested = false;
    known().clear();
    pending().clear();
}

void mwmp::Disposition::onDialogueStart(const MWWorld::Ptr& actor)
{
    const std::string key = keyOf(actor);
    if (key.empty())
        return;
    if (const auto value = knownValue(key))
        setBase(actor, *value);
}
