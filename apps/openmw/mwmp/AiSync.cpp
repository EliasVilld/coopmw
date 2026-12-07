#include <algorithm>
#include <chrono>
#include <map>
#include <vector>

#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Utils.hpp>
#include <components/settings/values.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"

#include "ActorList.hpp"
#include "ActorSync.hpp"
#include "AiSync.hpp"
#include "CellController.hpp"
#include "DedicatedPlayer.hpp"
#include "LocalActor.hpp"
#include "LocalPlayer.hpp"
#include "Main.hpp"
#include "Networking.hpp"
#include "PlayerRegistry.hpp"

using namespace mwmp;

namespace
{
    // Last "stop combat" sent per copied actor (sendStopCombat, at most one per second)
    std::map<ESM::RefNum, std::chrono::steady_clock::time_point> sStopCombatLastSent;
}

bool mwmp::AiSync::isAIEnabled()
{
    return mwmp::Main::isConnected() || MWBase::Environment::get().getMechanicsManager()->isAIActive();
}

bool mwmp::AiSync::isAIRunHere(const MWWorld::Ptr& ptr)
{
    if (!mwmp::Main::isConnected())
        return true;
    return mwmp::Main::get().getCellController()->isLocalActor(ptr);
}

float mwmp::AiSync::getProcessingDistance2(const MWWorld::Ptr& actor, const osg::Vec3f& playerPos)
{
    const osg::Vec3f actorPos = actor.getRefData().getPosition().asVec3();
    float distance2 = (playerPos - actorPos).length2();
    const float range = static_cast<float>(Settings::game().mActorsProcessingRange);
    // The other players only matter for the few actors out of range of the local one
    if (distance2 <= range * range || !mwmp::Main::isConnected() || !actor.isInCell() || !isAIRunHere(actor))
        return distance2;
    const ESM::Cell& cell = actor.getCell()->getCell()->getEsm3();
    for (const auto& [guid, player] : PlayerRegistry::getPlayers())
    {
        if (player == nullptr || player->getPtr().isEmpty())
            continue;
        const bool sameSpace = cell.isExterior() && player->cell.isExterior();
        if (sameSpace || Main::get().getCellController()->isSameCell(cell, player->cell))
            distance2 = std::min(distance2, (player->position.asVec3() - actorPos).length2());
    }
    return distance2;
}

bool mwmp::AiSync::isAIToggleBlocked()
{
    if (!mwmp::Main::isConnected())
        return false;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "AI toggling is not available in coop");
    return true;
}

void mwmp::AiSync::sendStartCombat(const MWWorld::Ptr& actor, const MWWorld::Ptr& target)
{
    if (!mwmp::Main::isConnected() || actor.isEmpty() || target.isEmpty() || !actor.isInCell()
        || !mwmp::Main::get().getLocalPlayer()->isLoggedIn()
        || !mwmp::Main::get().getCellController()->isLocalActor(actor))
        return;
    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = actor.getCell()->getCell()->getEsm3();
    actorList->addAiActor(actor, target, mwmp::BaseActorList::COMBAT);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sending ID_ACTOR_AI start combat of %s against %s",
        actor.getCellRef().getRefId().toDebugString().c_str(), target.getCellRef().getRefId().toDebugString().c_str());
    actorList->sendAiActors();
}

void mwmp::AiSync::sendOngoingFights(const MWWorld::Ptr& actor)
{
    if (!mwmp::Main::isConnected() || actor.isEmpty() || !actor.isInCell()
        || !mwmp::Main::get().getLocalPlayer()->isLoggedIn())
        return;
    const MWMechanics::CreatureStats& stats = actor.getClass().getCreatureStats(actor);
    std::vector<MWWorld::Ptr> targets;
    if (stats.isDead() || !actor.getRefData().isEnabled() || !stats.getAiSequence().getCombatTargets(targets))
        return;
    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = actor.getCell()->getCell()->getEsm3();
    // The receiver puts each fight in front of the previous ones: the current one goes last
    for (auto target = targets.rbegin(); target != targets.rend(); ++target)
    {
        // A fight waiting behind the current one can outlive its target (a player who left)
        if (!target->isEmpty() && target->getCellRef().getCount() > 0)
            actorList->addAiActor(actor, *target, mwmp::BaseActorList::COMBAT);
    }
    actorList->sendAiActors();
}

void mwmp::AiSync::sendStopCombat(const MWWorld::Ptr& actor, bool wasInCombat)
{
    if (actor.isEmpty() || !actor.isInCell() || !mwmp::Main::get().getLocalPlayer()->isLoggedIn())
        return;
    if (!wasInCombat)
    {
        if (!mwmp::Main::get().getCellController()->isDedicatedActor(actor))
            return;
        const auto now = std::chrono::steady_clock::now();
        auto& last = sStopCombatLastSent[actor.getCellRef().getRefNum()];
        if (now - last < std::chrono::seconds(1))
            return;
        last = now;
    }
    mwmp::BaseActor baseActor;
    baseActor.refNum = actor.getCellRef().getMpRefNum();
    baseActor.mpNum = actor.getCellRef().getMpNum();
    baseActor.aiAction = mwmp::BaseActorList::COMBAT;
    baseActor.hasAiTarget = false;

    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = actor.getCell()->getCell()->getEsm3();
    actorList->addAiActor(baseActor);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sending ID_ACTOR_AI stop combat about %s %i-%i",
        actor.getCellRef().getRefId().toDebugString().c_str(), baseActor.refNum, baseActor.mpNum);
    actorList->sendAiActors();
}

void mwmp::AiSync::reset()
{
    sStopCombatLastSent.clear();
}
