#include "AnimLog.hpp"

#include <cstdlib>
#include <map>
#include <set>
#include <sstream>

#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/aisequence.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/drawstate.hpp"
#include "../mwmechanics/movement.hpp"
#include "../mwrender/animation.hpp"
#include "../mwrender/animationpriority.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/ptr.hpp"

#include "CellController.hpp"
#include "DedicatedActor.hpp"
#include "DedicatedPlayer.hpp"
#include "LocalActor.hpp"
#include "Main.hpp"
#include "PlayerRegistry.hpp"

namespace
{
    std::set<std::string>& watched()
    {
        static std::set<std::string> ids = [] {
            std::set<std::string> result;
            if (const char* env = std::getenv("TES3MP_ANIM_LOG"))
            {
                std::stringstream stream(env);
                std::string item;
                while (std::getline(stream, item, ','))
                    if (!item.empty())
                        result.insert(Misc::StringUtils::lowerCase(item));
            }
            return result;
        }();
        return ids;
    }

    bool isWatched(const MWWorld::Ptr& ptr)
    {
        const std::set<std::string>& ids = watched();
        if (ids.empty())
            return false;
        if (ids.count("all"))
            return true;
        return ids.count(Misc::StringUtils::lowerCase(ptr.getCellRef().getRefId().serializeText())) != 0;
    }

    const char* drawStateName(const MWWorld::Ptr& ptr)
    {
        switch (ptr.getClass().getCreatureStats(ptr).getDrawState())
        {
            case MWMechanics::DrawState::Weapon:
                return "weapon";
            case MWMechanics::DrawState::Spell:
                return "spell";
            default:
                return "nothing";
        }
    }
}

std::string mwmp::AnimLog::role(const MWWorld::Ptr& ptr)
{
    if (ptr == MWMechanics::getPlayer())
        return "player";
    if (mwmp::PlayerRegistry::isDedicatedPlayer(ptr))
    {
        const mwmp::DedicatedPlayer* remote = mwmp::PlayerRegistry::getPlayer(ptr);
        return "remote-player:" + (remote != nullptr ? remote->npc.mName : std::string("?"));
    }
    mwmp::CellController* cells = mwmp::Main::get().getCellController();
    if (cells->isLocalActor(ptr))
        return "local-actor";
    if (cells->isDedicatedActor(ptr))
        return "dedicated-actor";
    return "unsynced";
}

void mwmp::AnimLog::onPlay(const MWWorld::Ptr& ptr, std::string_view group, const MWRender::AnimPriority& priority,
    int blendMask, std::string_view start, std::string_view stop, float startpoint, unsigned int loops)
{
    if (ptr.isEmpty() || !ptr.getClass().isActor() || !isWatched(ptr))
        return;
    const MWMechanics::Movement& move = ptr.getClass().getMovementSettings(ptr);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO,
        "[ANIM] play %s %u (%s) group=%s prio=%d/%d/%d/%d mask=%d loops=%u range=%s..%s from=%.2f draw=%s "
        "move=%.2f,%.2f,%.2f rot=%.3f",
        ptr.getCellRef().getRefId().serializeText().c_str(), ptr.getCellRef().getRefNum().mIndex, role(ptr).c_str(),
        std::string(group).c_str(), priority.mPriority[0], priority.mPriority[1], priority.mPriority[2],
        priority.mPriority[3], blendMask, loops, std::string(start).c_str(), std::string(stop).c_str(), startpoint,
        drawStateName(ptr), move.mPosition[0], move.mPosition[1], move.mPosition[2], move.mRotation[2]);
}

void mwmp::AnimLog::onMoveState(const MWWorld::Ptr& ptr, int moveState, float rotation, float effectiveRotation)
{
    if (ptr.isEmpty() || !isWatched(ptr))
        return;
    static std::map<const void*, int> lastState;
    const void* key = ptr.getBase();
    auto it = lastState.find(key);
    if (it != lastState.end() && it->second == moveState)
        return;
    lastState[key] = moveState;
    const MWMechanics::CreatureStats& stats = ptr.getClass().getCreatureStats(ptr);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[ANIM] movestate %s %u (%s) state=%d rot=%.4f effective=%.4f ai=%d",
        ptr.getCellRef().getRefId().serializeText().c_str(), ptr.getCellRef().getRefNum().mIndex, role(ptr).c_str(),
        moveState, rotation, effectiveRotation, static_cast<int>(stats.getAiSequence().getTypeId()));
}

std::string mwmp::AnimLog::setWatch(const std::string& refId, bool on)
{
    const std::string id = Misc::StringUtils::lowerCase(refId);
    if (on)
        watched().insert(id);
    else if (id == "all")
        watched().clear();
    else
        watched().erase(id);
    std::string list;
    for (const std::string& entry : watched())
        list += (list.empty() ? "" : ",") + entry;
    return "animlog=" + (list.empty() ? std::string("-") : list);
}

std::string mwmp::AnimLog::describe(const MWWorld::Ptr& ptr)
{
    std::ostringstream out;
    out << "role=" << role(ptr);
    const MWRender::Animation* anim = MWBase::Environment::get().getWorld()->getAnimation(ptr);
    static const char* groups[] = { "lower", "torso", "larm", "rarm" };
    for (int i = 0; i < MWRender::Num_BoneGroups; ++i)
    {
        out << ' ' << groups[i] << '=';
        std::string_view active
            = anim != nullptr ? anim->getActiveGroup(static_cast<MWRender::BoneGroup>(i)) : std::string_view();
        if (active.empty())
        {
            out << '-';
            continue;
        }
        float complete = 0.f;
        anim->getInfo(active, &complete);
        out << active << '@' << static_cast<int>(complete * 100.f) << '%';
    }
    const MWMechanics::Movement& move = ptr.getClass().getMovementSettings(ptr);
    const MWMechanics::CreatureStats& stats = ptr.getClass().getCreatureStats(ptr);
    out.setf(std::ios::fixed);
    out.precision(2);
    out << " draw=" << drawStateName(ptr) << " move=" << move.mPosition[0] << ',' << move.mPosition[1] << ','
        << move.mPosition[2] << " rot=" << move.mRotation[0] << ',' << move.mRotation[2] << " ai=" << static_cast<int>(stats.getAiSequence().getTypeId())
        << " attacking=" << stats.getAttackingOrSpell();
    // Movement intent exchanged over the network (sent by the authority, applied every frame on the copy)
    mwmp::CellController* cells = mwmp::Main::get().getCellController();
    const ESM::Position* direction = nullptr;
    if (cells->isDedicatedActor(ptr))
    {
        mwmp::DedicatedActor* copy = cells->getDedicatedActor(ptr);
        direction = &copy->direction;
        // The network state is applied to copy->getPtr(): it must be the object shown on screen
        const MWWorld::Ptr applied = copy->getPtr();
        out << " net_ptr=" << (applied == ptr ? "same" : "OTHER");
        if (applied != ptr && !applied.isEmpty())
        {
            const ESM::Position& pos = applied.getRefData().getPosition();
            out << "(refnum " << applied.getCellRef().getRefNum().mIndex << " at " << static_cast<int>(pos.pos[0])
                << ',' << static_cast<int>(pos.pos[1]) << " enabled=" << applied.getRefData().isEnabled()
                << " count=" << applied.getCellRef().getCount() << ")";
        }
    }
    else if (cells->isLocalActor(ptr))
        direction = &cells->getLocalActor(ptr)->direction;
    if (direction != nullptr)
        out << " net_dir=" << direction->pos[0] << ',' << direction->pos[1] << ',' << direction->pos[2]
            << " net_rot=" << direction->rot[0] << ',' << direction->rot[2];
    return out.str();
}
