#include "CrimeSync.hpp"

#include <chrono>
#include <map>
#include <sstream>

#include <components/esm3/loadmgef.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwgui/mode.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/aipursue.hpp"
#include "../mwmechanics/aisequence.hpp"
#include "../mwmechanics/combat.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/npcstats.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/scene.hpp"

#include "CoopChannel.hpp"
#include "DedicatedPlayer.hpp"
#include "DispositionSync.hpp"
#include "LocalPlayer.hpp"
#include "Main.hpp"
#include "ActorSync.hpp"
#include "AiSync.hpp"
#include "PlayerRegistry.hpp"

namespace
{
    bool isOnline()
    {
        return mwmp::Main::isConnected() && mwmp::Main::get().getLocalPlayer()->isLoggedIn();
    }

    std::string guidText(const RakNet::RakNetGUID& guid)
    {
        return std::to_string(guid.g);
    }

    RakNet::RakNetGUID guidFrom(const std::string& text)
    {
        RakNet::RakNetGUID guid;
        try
        {
            guid.g = std::stoull(text);
        }
        catch (const std::exception&)
        {
            guid.g = 0;
        }
        return guid;
    }

    // NPC of an active cell from its disposition key ("<refNum>-<mpNum> <refId>")
    MWWorld::Ptr findNpc(const std::string& key)
    {
        unsigned int refNum = 0;
        unsigned int mpNum = 0;
        char dash = 0;
        std::istringstream stream(key);
        if (!(stream >> refNum >> dash >> mpNum) || dash != '-')
            return {};
        std::string refId;
        std::getline(stream >> std::ws, refId);
        if (refId.empty())
            return {};
        for (MWWorld::CellStore* cellStore : MWBase::Environment::get().getWorldScene()->getActiveCells())
        {
            const MWWorld::Ptr ptr = cellStore->searchExact(refNum, mpNum, ESM::RefId::stringRefId(refId), true);
            if (!ptr.isEmpty() && ptr.getClass().isNpc())
                return ptr;
        }
        return {};
    }

    std::vector<std::string> fields(const std::string& payload)
    {
        std::vector<std::string> out;
        std::istringstream stream(payload);
        std::string field;
        while (std::getline(stream, field, '\t'))
            out.push_back(field);
        return out;
    }

    // Authority of the guard: runs the pursuit of the player who asked for it
    void onPursueRequest(const std::vector<std::string>& args)
    {
        // pursue <guard key> <player guid> <bounty>
        if (args.size() < 4)
            return;
        const MWWorld::Ptr guard = findNpc(args[1]);
        if (guard.isEmpty() || !mwmp::AiSync::isAIRunHere(guard))
            return;
        mwmp::DedicatedPlayer* criminal = mwmp::PlayerRegistry::getPlayer(guidFrom(args[2]));
        if (criminal == nullptr || criminal->getPtr().isEmpty())
            return;
        const MWWorld::Ptr target = criminal->getPtr();
        int bounty = 0;
        try
        {
            bounty = std::stoi(args[3]);
        }
        catch (const std::exception&)
        {
            return;
        }
        // The server does not share bounties (config.shareBounty false): AiPursue reads this one
        target.getClass().getNpcStats(target).setBounty(bounty);

        MWMechanics::NpcStats& guardStats = guard.getClass().getNpcStats(guard);
        if (guardStats.isDead())
            return;
        guardStats.setAlarmed(true);
        if (!guardStats.getAiSequence().isInPursuit())
            guardStats.getAiSequence().stack(MWMechanics::AiPursue(target), guard);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[CRIME] %s pursues player %s (bounty %d) for its client",
            args[1].c_str(), criminal->npc.mName.c_str(), bounty);
    }

    // Client of the pursued player: the guard (a copy here) has reached it
    void onArrest(const std::vector<std::string>& args)
    {
        // arrest <guard key> <player guid>
        if (args.size() < 3 || guidFrom(args[2]) != mwmp::Main::get().getLocalPlayer()->guid)
            return;
        const MWWorld::Ptr guard = findNpc(args[1]);
        const MWWorld::Ptr player = MWMechanics::getPlayer();
        if (guard.isEmpty() || player.getClass().getNpcStats(player).getBounty() <= 0
            || player.getClass().getCreatureStats(player).isDead() || mwmp::CrimeSync::deferArrest(player))
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[CRIME] arrest by %s ignored", args[1].c_str());
            return;
        }
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[CRIME] arrested by %s", args[1].c_str());
        mwmp::Main::get().getLocalPlayer()->diedSinceArrestAttempt = false;
        mwmp::Main::get().getLocalPlayer()->closeInventoryWindows();
        MWBase::Environment::get().getWindowManager()->pushGuiMode(MWGui::GM_Dialogue, guard);
    }

    void onReceived(const std::string&, const std::string& payload)
    {
        const std::vector<std::string> args = fields(payload);
        if (args.empty())
            return;
        if (args[0] == "pursue")
            onPursueRequest(args);
        else if (args[0] == "arrest")
            onArrest(args);
    }

    const bool registered = [] {
        mwmp::CoopChannel::addListener(mwmp::CrimeSync::Channel, onReceived);
        return true;
    }();
}

void mwmp::CrimeSync::onSpellHitCopy(const MWWorld::Ptr& caster, const MWWorld::Ptr& target,
    const ESM::EffectList& effects, ESM::RangeType range)
{
    if (!isOnline() || caster.isEmpty() || caster != MWMechanics::getPlayer() || target.isEmpty()
        || !mwmp::ActorSync::isCopy(target))
        return;

    // Same test as applyMagicEffect for the actors run here: a harmful effect notifies the target
    bool harmful = false;
    const auto& store = MWBase::Environment::get().getESMStore()->get<ESM::MagicEffect>();
    for (const ESM::IndexedENAMstruct& effect : effects.mList)
    {
        const ESM::MagicEffect* magicEffect = store.search(effect.mData.mEffectID);
        if (effect.mData.mRange == range && magicEffect != nullptr
            && (magicEffect->mData.mFlags & ESM::MagicEffect::Harmful))
            harmful = true;
    }
    if (!harmful)
        return;

    // Npc::onHit without damage (the authority applies the effects): assault, combat, hit attempt actor
    MWMechanics::CreatureStats& stats = target.getClass().getCreatureStats(target);
    if (stats.isDead() || stats.getAiSequence().isInCombat(caster))
        return;
    stats.setAttacked(true);
    if (MWMechanics::friendlyHit(caster, target, false))
        return;
    MWBase::Environment::get().getMechanicsManager()->actorAttacked(target, caster);
    if (!stats.getHitAttemptActor().isSet())
        stats.setHitAttemptActor(caster.getCellRef().getRefNum());
}

void mwmp::CrimeSync::onHitCopy(
    const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim, MWMechanics::DamageSourceType sourceType)
{
    if (!isOnline() || attacker.isEmpty() || attacker != MWMechanics::getPlayer() || !mwmp::ActorSync::isCopy(victim)
        || victim.getClass().getCreatureStats(victim).isDead())
        return;
    // A missed hit does all of this and nothing else. The weapon is left out: the scripts that wait for it
    // (HitAttemptOnMe) already run on the authority, which knows it
    victim.getClass().onHit(victim, {}, ESM::RefId(), attacker, false, sourceType);
}

void mwmp::CrimeSync::onCopyDeath(const MWWorld::Ptr& victim, const Target& killer)
{
    if (!isOnline() || victim.isEmpty() || !killer.isPlayer
        || killer.guid != mwmp::Main::get().getLocalPlayer()->guid)
        return;
    // Already reported here (melee: the local hit killed the copy and called actorKilled)
    if (victim.getClass().getCreatureStats(victim).hasBeenMurdered())
        return;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[CRIME] %s killed by the local player (authority's death report)",
        victim.getCellRef().getRefId().toDebugString().c_str());
    MWBase::Environment::get().getMechanicsManager()->actorKilled(victim, MWMechanics::getPlayer());
}

void mwmp::CrimeSync::onPursuit(const MWWorld::Ptr& guard, const MWWorld::Ptr& player, int bounty)
{
    if (!isOnline() || player != MWMechanics::getPlayer() || mwmp::AiSync::isAIRunHere(guard))
        return;
    const std::string key = mwmp::DispositionSync::keyOf(guard);
    if (key.empty())
        return;
    // The copy's AI does not run here: its pursuit would stay forever and block the next requests
    guard.getClass().getCreatureStats(guard).getAiSequence().stopPursuit();
    // Guards that see a player with a bounty over iCrimeThreshold ask every frame
    static std::map<std::string, std::chrono::steady_clock::time_point> lastSent;
    const auto now = std::chrono::steady_clock::now();
    const auto last = lastSent.find(key);
    if (last != lastSent.end() && now - last->second < std::chrono::seconds(5))
        return;
    lastSent[key] = now;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[CRIME] pursuit by copy %s asked to its authority (bounty %d)",
        key.c_str(), bounty);
    mwmp::CoopChannel::send(Channel,
        "pursue\t" + key + "\t" + guidText(mwmp::Main::get().getLocalPlayer()->guid) + "\t" + std::to_string(bounty));
}

bool mwmp::CrimeSync::deferArrest(const MWWorld::Ptr& target)
{
    if (!mwmp::Main::isConnected() || target != MWMechanics::getPlayer())
        return false;
    MWBase::WindowManager* windowManager = MWBase::Environment::get().getWindowManager();
    return windowManager->containsMode(MWGui::GM_Dialogue) || windowManager->containsMode(MWGui::GM_Jail);
}

bool mwmp::CrimeSync::arrestRemotePlayer(const MWWorld::Ptr& guard, const MWWorld::Ptr& target)
{
    if (!mwmp::PlayerRegistry::isDedicatedPlayer(target))
        return false;
    mwmp::DedicatedPlayer* criminal = mwmp::PlayerRegistry::getPlayer(target);
    const std::string key = mwmp::DispositionSync::keyOf(guard);
    if (criminal != nullptr && !key.empty() && isOnline())
    {
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[CRIME] %s reached player %s: arrest sent", key.c_str(),
            criminal->npc.mName.c_str());
        mwmp::CoopChannel::send(Channel, "arrest\t" + key + "\t" + guidText(criminal->guid));
    }
    return true;
}
