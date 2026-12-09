#include "AiSettingSync.hpp"

#include <array>
#include <cstdlib>
#include <map>
#include <optional>
#include <sstream>
#include <string>

#include <components/interpreter/context.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwscript/interpretercontext.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/scene.hpp"

#include "AiSync.hpp"
#include "CellController.hpp"
#include "CoopChannel.hpp"
#include "DedicatedPlayer.hpp"
#include "GlobalScriptSync.hpp"
#include "Main.hpp"
#include "NetId.hpp"
#include "PlayerRegistry.hpp"

namespace
{
    constexpr const char* sChannel = "actor.aisetting";
    constexpr int sSettingCount = 4;

    struct State
    {
        std::array<std::optional<int>, sSettingCount> mKnown; // last values sent or received
        std::array<std::optional<int>, sSettingCount> mWaiting; // received while the actor was not loaded
    };

    // By "<refNum>-<mpNum>"
    std::map<std::string, State>& states()
    {
        static std::map<std::string, State> instance;
        return instance;
    }

    bool isSynced(const MWWorld::Ptr& actor)
    {
        return !actor.isEmpty() && actor.isInCell() && actor.getClass().isActor()
            && actor != MWBase::Environment::get().getWorld()->getPlayerPtr()
            && !mwmp::PlayerRegistry::isDedicatedPlayer(actor)
            && (actor.getCellRef().getMpRefNum() != 0 || actor.getCellRef().getMpNum() != 0);
    }

    std::string indexOf(const MWWorld::Ptr& actor)
    {
        return std::to_string(actor.getCellRef().getMpRefNum()) + "-" + std::to_string(actor.getCellRef().getMpNum());
    }

    // Same writes as the script instructions (OpSetAiSetting)
    void apply(const MWWorld::Ptr& actor, int setting, int value)
    {
        const MWMechanics::AiSetting index = static_cast<MWMechanics::AiSetting>(setting);
        actor.getClass().getCreatureStats(actor).setAiSetting(index, value);
        actor.getClass().setBaseAISetting(actor.getCellRef().getRefId(), index, value);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "AI setting %d of %s (%s) set to %d by another player", setting,
            mwmp::netId(actor.getCellRef().getRefId()).c_str(), indexOf(actor).c_str(), value);
    }

    MWWorld::Ptr findLoaded(const std::string& index, const std::string& refId)
    {
        unsigned int refNum = 0;
        unsigned int mpNum = 0;
        char dash = 0;
        std::istringstream stream(index);
        if (!(stream >> refNum >> dash >> mpNum) || dash != '-')
            return {};
        for (MWWorld::CellStore* store : MWBase::Environment::get().getWorldScene()->getActiveCells())
        {
            const MWWorld::Ptr ptr = store->searchExact(refNum, mpNum, ESM::RefId::stringRefId(refId), true);
            if (!ptr.isEmpty())
                return ptr;
        }
        return {};
    }

    // Whether a player other than the local one has this cell loaded, so that their client runs its actors
    bool isLoadedByOtherPlayer(const ESM::Cell& cell)
    {
        for (const auto& [guid, player] : mwmp::PlayerRegistry::getPlayers())
        {
            if (player == nullptr || player->getPtr().isEmpty()) // not in the game yet
                continue;
            if (cell.isExterior() && player->cell.isExterior())
            {
                if (std::abs(cell.getGridX() - player->cell.getGridX()) <= 1
                    && std::abs(cell.getGridY() - player->cell.getGridY()) <= 1)
                    return true;
            }
            else if (mwmp::Main::get().getCellController()->isSameCell(cell, player->cell))
                return true;
        }
        return false;
    }

    // For an actor whose AI this client does not run: whether the change made by this context is still sent from here.
    // Only when no client has the actor loaded here as a copy of another one's (its cell is not active here), and then
    // for the console or a shared global script, which run on this client alone, or for a script that every client
    // runs (startup scripts) when no other player has the cell loaded: otherwise the client that runs the actor
    // sends it, from its own run of that script
    bool sendsForUnrunActor(const MWWorld::Ptr& actor, unsigned short contextType, const Interpreter::Context& context)
    {
        if (contextType != Interpreter::Context::SCRIPT_GLOBAL && contextType != Interpreter::Context::CONSOLE)
            return false;
        if (MWBase::Environment::get().getWorldScene()->isCellActive(*actor.getCell()))
            return false;
        if (contextType == Interpreter::Context::CONSOLE || mwmp::GlobalScriptSync::isShared(context))
            return true;
        return !isLoadedByOtherPlayer(actor.getCell()->getCell()->getEsm3());
    }

    void onReceived(const std::string&, const std::string& payload)
    {
        std::istringstream lines(payload);
        std::string line;
        while (std::getline(lines, line))
        {
            std::istringstream fields(line);
            std::string index;
            std::string refId;
            int setting = -1;
            int value = 0;
            if (!std::getline(fields, index, '\t') || !std::getline(fields, refId, '\t') || !(fields >> setting >> value)
                || setting < 0 || setting >= sSettingCount)
                continue;
            State& state = states()[index];
            state.mKnown[setting] = value;
            const MWWorld::Ptr actor = findLoaded(index, refId);
            if (isSynced(actor))
            {
                state.mWaiting[setting].reset();
                apply(actor, setting, value);
            }
            else
                state.mWaiting[setting] = value;
        }
    }

    const bool sRegistered = [] {
        mwmp::CoopChannel::addListener(sChannel, onReceived);
        return true;
    }();
}

void mwmp::AiSettingSync::onScripted(
    const MWWorld::Ptr& actor, MWMechanics::AiSetting setting, const Interpreter::Context& context)
{
    if (!CoopChannel::isOpen() || !isSynced(actor))
        return;
    const auto* scriptContext = dynamic_cast<const MWScript::InterpreterContext*>(&context);
    const unsigned short contextType
        = scriptContext != nullptr ? scriptContext->getContextType() : Interpreter::Context::SCRIPT_LOCAL;
    // A console order on an actor run by another client stays on the client that types it, as for ModFight/SetFight
    // (see onScriptedFight)
    if (contextType != Interpreter::Context::DIALOGUE && !AiSync::isAIRunHere(actor)
        && !sendsForUnrunActor(actor, contextType, context))
        return;

    const int index = static_cast<int>(setting);
    const int value = actor.getClass().getCreatureStats(actor).getAiSetting(setting).getBase();
    State& state = states()[indexOf(actor)];
    if (state.mKnown[index] == value)
        return;
    const std::string payload = actor.getCell()->getCell()->getEsm3().getShortDescription() + "\t" + indexOf(actor) + "\t"
        + netId(actor.getCellRef().getRefId()) + "\t" + std::to_string(index) + "\t" + std::to_string(value);
    if (CoopChannel::send(sChannel, payload))
    {
        state.mKnown[index] = value;
        state.mWaiting[index].reset();
    }
}

void mwmp::AiSettingSync::onActorLoaded(const MWWorld::Ptr& actor)
{
    if (!isSynced(actor))
        return;
    const auto it = states().find(indexOf(actor));
    if (it == states().end())
        return;
    for (int setting = 0; setting < sSettingCount; ++setting)
    {
        std::optional<int>& waiting = it->second.mWaiting[setting];
        if (!waiting)
            continue;
        apply(actor, setting, *waiting);
        waiting.reset();
    }
}

void mwmp::AiSettingSync::reset()
{
    states().clear();
}
