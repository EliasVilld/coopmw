#include <algorithm>
#include <chrono>
#include <map>
#include <string>
#include <vector>

#include <components/interpreter/context.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Utils.hpp>
#include <components/settings/values.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/actors.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/aiescort.hpp"
#include "../mwmechanics/aifollow.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"

#include "ActorList.hpp"
#include "ActorSync.hpp"
#include "AiSync.hpp"
#include "CellController.hpp"
#include "ClientSettings.hpp"
#include "CoopChannel.hpp"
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

    // Actors seen following or escorting a player (unique index, AI action): kept while they change cell or authority
    std::map<std::string, unsigned int> sFollowers;

    // Player fought by each actor run here (unique index)
    std::map<std::string, RakNet::RakNetGUID> sFights;

    bool isFollow(const MWMechanics::AiPackage& package)
    {
        return package.getTypeId() == MWMechanics::AiPackageTypeId::Follow
            && !static_cast<const MWMechanics::AiFollow&>(package).isCommanded();
    }

    bool isEscort(const MWMechanics::AiPackage& package)
    {
        return package.getTypeId() == MWMechanics::AiPackageTypeId::Escort;
    }

    // Each of the two replaces the other
    const MWMechanics::AiPackage* findFollowOrEscort(const MWMechanics::AiSequence& sequence)
    {
        for (const auto& package : sequence)
        {
            if (isFollow(*package) || isEscort(*package))
                return package.get();
        }
        return nullptr;
    }

    unsigned int getAction(const MWMechanics::AiPackage& package)
    {
        return isEscort(package) ? mwmp::BaseActorList::ESCORT : mwmp::BaseActorList::FOLLOW;
    }

    mwmp::BaseActor makeAiActor(const MWWorld::Ptr& actor, unsigned int action)
    {
        mwmp::BaseActor baseActor;
        baseActor.refNum = actor.getCellRef().getMpRefNum();
        baseActor.mpNum = actor.getCellRef().getMpNum();
        baseActor.aiAction = action;
        baseActor.hasAiTarget = false;
        baseActor.aiDistance = 0;
        baseActor.aiDuration = 0;
        baseActor.aiShouldRepeat = false;
        baseActor.aiCoordinates = {};
        return baseActor;
    }

    mwmp::BaseActor makeEscort(
        const MWWorld::Ptr& actor, const MWWorld::Ptr& target, float duration, const osg::Vec3f& destination)
    {
        mwmp::BaseActor baseActor = makeAiActor(actor, mwmp::BaseActorList::ESCORT);
        baseActor.hasAiTarget = true;
        baseActor.aiTarget = mwmp::ActorSync::getTarget(target);
        baseActor.aiDuration = static_cast<unsigned int>(std::max(duration, 0.f));
        for (int i = 0; i < 3; ++i)
            baseActor.aiCoordinates.pos[i] = destination[i];
        return baseActor;
    }
}

bool mwmp::AiSync::isAIEnabled()
{
    return mwmp::Main::isConnected() || MWBase::Environment::get().getMechanicsManager()->isAIActive();
}

bool mwmp::AiSync::canSayGreeting(const MWWorld::Ptr& actor)
{
    const bool enabled = ClientSettings::npcGreetings();
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Greeting of %s to the local player: %s", actor.getCellRef().getRefId().toDebugString().c_str(),
        enabled ? "voiced" : "silent (setting)");
    return enabled;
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

void mwmp::AiSync::onScriptedFight(const MWWorld::Ptr& actor, unsigned short contextType)
{
    if (contextType != Interpreter::Context::DIALOGUE || !mwmp::Main::isConnected() || !actor.isInCell()
        || isAIRunHere(actor))
        return;
    const MWWorld::Ptr player = MWMechanics::getPlayer();
    const MWMechanics::CreatureStats& stats = actor.getClass().getCreatureStats(actor);
    MWBase::MechanicsManager* mechanicsManager = MWBase::Environment::get().getMechanicsManager();
    if (actor == player || stats.isDead() || stats.getAiSequence().isInCombat(player)
        || !mechanicsManager->isAggressive(actor, player)
        || !MWBase::Environment::get().getWorld()->getLOS(actor, player))
        return;
    mechanicsManager->startCombat(actor, player, nullptr);

    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = actor.getCell()->getCell()->getEsm3();
    actorList->addAiActor(actor, player, mwmp::BaseActorList::COMBAT);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sending ID_ACTOR_AI start combat of %s, made hostile by a dialogue",
        actor.getCellRef().getRefId().toDebugString().c_str());
    actorList->sendAiActors();
}

void mwmp::AiSync::sendOngoingAi(const MWWorld::Ptr& actor)
{
    if (!mwmp::Main::isConnected() || actor.isEmpty() || !actor.isInCell()
        || !mwmp::Main::get().getLocalPlayer()->isLoggedIn())
        return;
    const MWMechanics::CreatureStats& stats = actor.getClass().getCreatureStats(actor);
    std::vector<MWWorld::Ptr> targets;
    if (stats.isDead() || !actor.getRefData().isEnabled())
        return;
    stats.getAiSequence().getCombatTargets(targets);
    const MWMechanics::AiPackage* follow = findFollowOrEscort(stats.getAiSequence());
    const MWWorld::Ptr followed = follow != nullptr ? follow->getTarget() : MWWorld::Ptr();
    const bool followsPlayer = !followed.isEmpty() && ActorSync::getTarget(followed).isPlayer;
    if (targets.empty() && !followsPlayer)
        return;
    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = actor.getCell()->getCell()->getEsm3();
    // Before the fights, which a new follow would stop
    if (followsPlayer && isEscort(*follow))
        actorList->addAiActor(makeEscort(actor, followed, follow->getDuration().value_or(0.f), follow->getDestination()));
    else if (followsPlayer)
        actorList->addAiActor(actor, followed, mwmp::BaseActorList::FOLLOW);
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

namespace
{
    // The remote players standing in the loaded cells
    std::vector<MWWorld::Ptr> getRemotePlayersInScene()
    {
        std::vector<MWWorld::Ptr> ptrs;
        if (!mwmp::Main::isConnected())
            return ptrs;
        for (const auto& [guid, player] : mwmp::PlayerRegistry::getPlayers())
        {
            if (player == nullptr)
                continue;
            const MWWorld::Ptr ptr = player->getPtr();
            if (!ptr.isEmpty() && ptr.isInCell() && ptr.getRefData().isEnabled())
                ptrs.push_back(ptr);
        }
        return ptrs;
    }
}

void mwmp::AiSync::addRemotePlayersFollowers(const MWMechanics::Actors& actors, std::set<MWWorld::Ptr>& followers)
{
    for (const MWWorld::Ptr& player : getRemotePlayersInScene())
        actors.getActorsFollowing(player, followers);
}

bool mwmp::AiSync::sidesWithRemotePlayer(const MWWorld::Ptr& actor, MWMechanics::SidingCache& cachedAllies)
{
    for (const MWWorld::Ptr& player : getRemotePlayersInScene())
    {
        if (cachedAllies.getActorsSidingWith(player).contains(actor))
            return true;
    }
    return false;
}

bool mwmp::AiSync::isFollowing(const MWWorld::Ptr& actor, const MWWorld::Ptr& target)
{
    for (const auto& package : actor.getClass().getCreatureStats(actor).getAiSequence())
    {
        if (isFollow(*package) && package->getTarget() == target)
            return true;
    }
    return false;
}

void mwmp::AiSync::stopFollowing(const MWWorld::Ptr& actor)
{
    sFollowers.erase(Main::get().getCellController()->generateMapIndex(actor));
    actor.getClass().getCreatureStats(actor).getAiSequence().erasePackagesIf(
        [](const auto& package) { return isFollow(*package); });
}

void mwmp::AiSync::stopEscorting(const MWWorld::Ptr& actor)
{
    sFollowers.erase(Main::get().getCellController()->generateMapIndex(actor));
    const osg::Vec3f position = actor.getRefData().getPosition().asVec3();
    actor.getClass().getCreatureStats(actor).getAiSequence().erasePackagesIf([&](const auto& package) {
        constexpr float arrived = 512.f;
        return isEscort(*package) && (package->getDestination() - position).length2() > arrived * arrived;
    });
}

void mwmp::AiSync::updateFollow(const MWWorld::Ptr& actor)
{
    const MWMechanics::CreatureStats& stats = actor.getClass().getCreatureStats(actor);
    if (stats.isDead())
        return;
    const MWMechanics::AiPackage* follow = findFollowOrEscort(stats.getAiSequence());
    if (follow == nullptr && sFollowers.empty())
        return;
    const std::string index = Main::get().getCellController()->generateMapIndex(actor);
    if (follow != nullptr)
    {
        // A followed player who has left keeps the follower
        const MWWorld::Ptr target = follow->getTarget();
        if (target.isEmpty())
            return;
        if (ActorSync::getTarget(target).isPlayer)
            sFollowers[index] = getAction(*follow);
        else
            sFollowers.erase(index);
        return;
    }
    const auto known = sFollowers.find(index);
    if (known == sFollowers.end())
        return;
    const mwmp::BaseActor baseActor = makeAiActor(actor, known->second);
    sFollowers.erase(known);

    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = actor.getCell()->getCell()->getEsm3();
    actorList->addAiActor(baseActor);
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sending ID_ACTOR_AI stop %s about %s %i-%i",
        baseActor.aiAction == mwmp::BaseActorList::ESCORT ? "escorting" : "following",
        actor.getCellRef().getRefId().toDebugString().c_str(), baseActor.refNum, baseActor.mpNum);
    actorList->sendAiActors();
}

bool mwmp::AiSync::isEscorting(const MWWorld::Ptr& actor, const osg::Vec3f& destination)
{
    for (const auto& package : actor.getClass().getCreatureStats(actor).getAiSequence())
    {
        if (isEscort(*package) && (package->getDestination() - destination).length2() < 1.f)
            return true;
    }
    return false;
}

void mwmp::AiSync::onScriptedEscort(
    const MWWorld::Ptr& actor, const ESM::RefId& targetId, float duration, const osg::Vec3f& destination)
{
    if (!Main::isConnected() || !Main::get().getLocalPlayer()->isLoggedIn() || !actor.isInCell()
        || isEscorting(actor, destination))
        return;
    const MWWorld::Ptr target = MWBase::Environment::get().getWorld()->searchPtr(targetId, true);
    if (target.isEmpty() || !ActorSync::getTarget(target).isPlayer)
        return;
    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = actor.getCell()->getCell()->getEsm3();
    actorList->addAiActor(makeEscort(actor, target, duration, destination));
    actorList->sendAiActors();
}

void mwmp::AiSync::onScriptedWander(const MWWorld::Ptr& actor, int distance, int duration, bool repeat)
{
    if (!Main::isConnected() || !Main::get().getLocalPlayer()->isLoggedIn() || !actor.isInCell() || isAIRunHere(actor))
        return;
    const MWMechanics::AiPackage* follow = findFollowOrEscort(actor.getClass().getCreatureStats(actor).getAiSequence());
    if (follow == nullptr || follow->getTarget().isEmpty() || !ActorSync::getTarget(follow->getTarget()).isPlayer)
        return;
    sFollowers.erase(Main::get().getCellController()->generateMapIndex(actor));

    mwmp::BaseActor wander = makeAiActor(actor, mwmp::BaseActorList::WANDER);
    wander.aiDistance = static_cast<unsigned int>(std::max(distance, 0));
    wander.aiDuration = static_cast<unsigned int>(std::max(duration, 0));
    wander.aiShouldRepeat = repeat;

    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = actor.getCell()->getCell()->getEsm3();
    actorList->addAiActor(wander);
    // Last: of the packages of an actor, the server script reads the last one
    actorList->addAiActor(makeAiActor(actor, getAction(*follow)));
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sending ID_ACTOR_AI wait about %s %i-%i",
        actor.getCellRef().getRefId().toDebugString().c_str(), wander.refNum, wander.mpNum);
    actorList->sendAiActors();
}

void mwmp::AiSync::updateFight(const MWWorld::Ptr& actor)
{
    const MWMechanics::CreatureStats& stats = actor.getClass().getCreatureStats(actor);
    const bool inCombat = !stats.isDead() && stats.getAiSequence().isInCombat();
    if (!inCombat && sFights.empty())
        return;
    const std::string index = Main::get().getCellController()->generateMapIndex(actor);
    if (inCombat)
    {
        std::vector<MWWorld::Ptr> targets;
        stats.getAiSequence().getCombatTargets(targets);
        for (const MWWorld::Ptr& target : targets)
        {
            if (!target.isEmpty() && ActorSync::getTarget(target).isPlayer)
            {
                sFights[index] = ActorSync::getTarget(target).guid;
                return;
            }
        }
    }
    const auto known = sFights.find(index);
    if (known == sFights.end())
        return;
    const RakNet::RakNetGUID guid = known->second;
    sFights.erase(known);
    // A player out of the cells loaded here has not ended the fight: their client takes it over
    Target target;
    target.guid = guid;
    const MWWorld::Ptr player = ActorSync::getPlayerPtr(target);
    if (!player.isEmpty() && player.getRefData().getBaseNode() != nullptr)
        CoopChannel::send("coop.fightended", index);
}

void mwmp::AiSync::reset()
{
    sFights.clear();
    sFollowers.clear();
    sStopCombatLastSent.clear();
}
