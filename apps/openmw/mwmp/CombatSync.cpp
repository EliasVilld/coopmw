#include <cctype>
#include <cmath>
#include <set>
#include <vector>

#include <components/esm3/loadcrea.hpp>
#include <components/esm3/loadnpc.hpp>
#include <components/esm3/loadweap.hpp>
#include <components/misc/rng.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Utils.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/luamanager.hpp" // hit handled by the victim's Lua combat scripts
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/aipackage.hpp"
#include "../mwmechanics/aisequence.hpp"
#include "../mwmechanics/combat.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/drawstate.hpp"
#include "../mwmechanics/npcstats.hpp"
#include "../mwmechanics/spellutil.hpp"
#include "../mwrender/animation.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/inventorystore.hpp"
#include "../mwworld/player.hpp"

#include "ActorSync.hpp"
#include "AiSync.hpp"
#include "CellController.hpp"
#include "CombatSync.hpp"
#include "CrimeSync.hpp"
#include "DedicatedActor.hpp"
#include "DedicatedPlayer.hpp"
#include "GameSettingsSync.hpp"
#include "HitResult.hpp"
#include "LocalActor.hpp"
#include "LocalPlayer.hpp"
#include "Main.hpp"
#include "NetId.hpp"
#include "Networking.hpp"
#include "PlayerRegistry.hpp"

using namespace mwmp;

bool mwmp::CombatSync::isUsingRangedWeapon(const MWWorld::Ptr& ptr)
{
    if (ptr.getClass().hasInventoryStore(ptr))
    {
        MWWorld::InventoryStore &inventoryStore = ptr.getClass().getInventoryStore(ptr);
        MWWorld::ContainerStoreIterator weaponSlot = inventoryStore.getSlot(
            MWWorld::InventoryStore::Slot_CarriedRight);

        if (weaponSlot != inventoryStore.end() && weaponSlot->getType() == ESM::Weapon::sRecordId)
        {
            const ESM::Weapon* weaponRecord = weaponSlot->get<ESM::Weapon>()->mBase;

            if (weaponRecord->mData.mType >= ESM::Weapon::MarksmanBow)
                return true;
        }
    }

    return false;
}

Attack *mwmp::CombatSync::getLocalAttack(const MWWorld::Ptr& ptr)
{
    if (ptr == MWMechanics::getPlayer())
        return &mwmp::Main::get().getLocalPlayer()->attack;
    else if (mwmp::Main::get().getCellController()->isLocalActor(ptr))
    {
        auto* a = mwmp::Main::get().getCellController()->getLocalActor(ptr);
        if (a) return &a->attack;
        else LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "getLocalAttack: getLocalActor nullptr for %s", ptr.getCellRef().getRefId().toDebugString().c_str());
    }
    return nullptr;
}

Attack *mwmp::CombatSync::getDedicatedAttack(const MWWorld::Ptr& ptr)
{
    if (mwmp::PlayerRegistry::isDedicatedPlayer(ptr))
        return &mwmp::PlayerRegistry::getPlayer(ptr)->attack;
    else if (mwmp::Main::get().getCellController()->isDedicatedActor(ptr))
    {
        auto* a = mwmp::Main::get().getCellController()->getDedicatedActor(ptr);
        if (a) return &a->attack;
        else LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "getDedicatedAttack: getDedicatedActor nullptr for %s", ptr.getCellRef().getRefId().toDebugString().c_str());
    }
    return nullptr;
}

void mwmp::CombatSync::sendLocalAttackNow(const MWWorld::Ptr& actor, Attack& attack)
{
    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = actor.getCell()->getCell()->getEsm3();
    actorList->addAttackActor(actor, attack);
    actorList->sendAttackActors();
    attack.shouldSend = false;
}

void mwmp::CombatSync::notifyDedicatedWindUp(const MWWorld::Ptr& ptr, bool instant)
{
    if (!mwmp::Main::get().getCellController()->isDedicatedActor(ptr))
        return;

    if (DedicatedActor* actor = mwmp::Main::get().getCellController()->getDedicatedActor(ptr))
        actor->onAttackWindUp(instant);
}

void mwmp::CombatSync::notifyDedicatedRelease(const MWWorld::Ptr& ptr)
{
    if (mwmp::PlayerRegistry::isDedicatedPlayer(ptr))
        mwmp::PlayerRegistry::getPlayer(ptr)->onAttackRelease();
}

std::string mwmp::CombatSync::chooseCreatureAttackGroup(const MWWorld::Ptr& ptr, std::string_view attackType,
    const std::string& randomGroup, const MWRender::Animation& animation)
{
    Attack* dedicatedAttack = getDedicatedAttack(ptr);
    std::string_view type = dedicatedAttack != nullptr ? std::string_view(dedicatedAttack->attackAnimation) : attackType;

    int index = 0;
    if (type == "chop")
        index = 1;
    else if (type == "slash")
        index = 2;
    else if (type == "thrust")
        index = 3;

    // randomGroup is "attackN" or "swimattackN": keep its prefix (swimming or not)
    std::string prefix = randomGroup;
    while (!prefix.empty() && std::isdigit(static_cast<unsigned char>(prefix.back())))
        prefix.pop_back();

    int count = 0;
    while (animation.hasAnimation(prefix + std::to_string(count + 1)))
        ++count;

    if (index == 0 || count == 0)
        return randomGroup;

    return prefix + std::to_string((index - 1) % count + 1);
}

void mwmp::CombatSync::recordLocalAttackType(const MWWorld::Ptr& ptr, const std::string& attackType)
{
    Attack* localAttack = getLocalAttack(ptr);
    if (localAttack != nullptr)
        localAttack->attackAnimation = attackType;
}

bool mwmp::CombatSync::resolveBlock(const MWWorld::Ptr& attacker, bool rolledBlock)
{
    if (mwmp::Attack* localAttack = getLocalAttack(attacker))
    {
        localAttack->block = rolledBlock;
        return rolledBlock;
    }
    if (mwmp::Attack* dedicatedAttack = getDedicatedAttack(attacker))
        return dedicatedAttack->block;
    return rolledBlock;
}

namespace
{
    // Several projectiles can be in the air at once: what one of them left in the attack (target, damage) is not for
    // the next one. A hit that still waits for the next network update leaves first.
    void forgetPreviousHit(const MWWorld::Ptr& attacker, mwmp::Attack& attack)
    {
        if (attack.shouldSend && attack.isHit)
        {
            if (attacker == MWMechanics::getPlayer())
                mwmp::Main::get().getLocalPlayer()->updateAttackOrCast();
            else
                mwmp::CombatSync::sendLocalAttackNow(attacker, attack);
        }
        mwmp::CombatSync::resetAttack(&attack);
    }

    // What Npc::onHit keeps for a player hit here, done here for a player hit by an actor run here, since the player's
    // own client applies the hit: who tried to hit that player, so that its followers and summons come to defend it
    // (Actors::engageCombat)
    void rememberHitOnPlayer(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim)
    {
        if (attacker.isEmpty() || !attacker.getClass().isActor() || !mwmp::PlayerRegistry::isDedicatedPlayer(victim)
            || !attacker.getClass().getCreatureStats(attacker).getAiSequence().isInCombat(victim)
            || mwmp::CombatSync::isTeamMember(attacker, victim))
            return;
        // An actor removed during its fight leaves its number to a remote player: Actors::update forgets it only for
        // the local player
        const auto isGone = [](ESM::RefNum actor) {
            const MWWorld::Ptr ptr = MWBase::Environment::get().getWorldModel()->getPtr(actor);
            return ptr.isEmpty() || !ptr.isInCell() || ptr.getCellRef().getCount() == 0;
        };
        MWMechanics::CreatureStats& stats = victim.getClass().getCreatureStats(victim);
        if (!stats.getHitAttemptActor().isSet() || isGone(stats.getHitAttemptActor()))
            stats.setHitAttemptActor(attacker.getCellRef().getRefNum());
    }
}

mwmp::Attack* mwmp::CombatSync::beginProjectileHit(const MWWorld::Ptr& attacker)
{
    Attack* localAttack = getLocalAttack(attacker);
    if (localAttack != nullptr)
    {
        forgetPreviousHit(attacker, *localAttack);
        localAttack->type = Attack::RANGED;
        localAttack->isHit = true;
        localAttack->success = true; // Unless the hit roll fails
    }
    return localAttack;
}

void mwmp::CombatSync::updateRangedAttack(const MWWorld::Ptr& actor, const MWWorld::Ptr& weapon, const MWWorld::Ptr& ammo,
    float& attackStrength, osg::Vec3f& launchPos, osg::Quat& orient)
{
    if (mwmp::Attack* localAttack = getLocalAttack(actor))
    {
        forgetPreviousHit(actor, *localAttack);
        // Several projectiles can be in the air at once, so the weapon and ammo travel with each shot
        localAttack->attackStrength = attackStrength;
        localAttack->rangedWeaponId = mwmp::netId(weapon.getCellRef().getRefId());
        localAttack->rangedAmmoId = ammo.isEmpty() ? std::string() : mwmp::netId(ammo.getCellRef().getRefId());
        localAttack->projectileOrigin.origin[0] = launchPos.x();
        localAttack->projectileOrigin.origin[1] = launchPos.y();
        localAttack->projectileOrigin.origin[2] = launchPos.z();
        localAttack->projectileOrigin.orientation[0] = orient.x();
        localAttack->projectileOrigin.orientation[1] = orient.y();
        localAttack->projectileOrigin.orientation[2] = orient.z();
        localAttack->projectileOrigin.orientation[3] = orient.w();
        localAttack->shouldSend = true;
        // The shot is the release the copies wait for, even when the button is already down again for the next one;
        // it leaves before updatePlayerAttack prepares that next press
        if (actor == MWMechanics::getPlayer())
        {
            localAttack->pressed = false;
            mwmp::Main::get().getLocalPlayer()->updateAttackOrCast();
        }
    }
    else if (mwmp::Attack* dedicatedAttack = getDedicatedAttack(actor))
    {
        attackStrength = dedicatedAttack->attackStrength;
        launchPos = osg::Vec3f(dedicatedAttack->projectileOrigin.origin[0], dedicatedAttack->projectileOrigin.origin[1],
            dedicatedAttack->projectileOrigin.origin[2]);
        orient = osg::Quat(dedicatedAttack->projectileOrigin.orientation[0], dedicatedAttack->projectileOrigin.orientation[1],
            dedicatedAttack->projectileOrigin.orientation[2], dedicatedAttack->projectileOrigin.orientation[3]);
    }
}

void mwmp::CombatSync::updatePlayerAttack(const MWWorld::Ptr& player, bool attackingOrSpell)
{
    if (player.getClass().getNpcStats(player).getDrawState() != MWMechanics::DrawState::Weapon)
        return;

    mwmp::Attack* localAttack = getLocalAttack(player);
    if (localAttack == nullptr || localAttack->pressed == attackingOrSpell)
        return;

    resetAttack(localAttack);
    localAttack->type = isUsingRangedWeapon(player) ? mwmp::Attack::RANGED : mwmp::Attack::MELEE;
    localAttack->pressed = attackingOrSpell;

    // Prepare this attack for sending as long as it's not a ranged attack that's being released, because the final
    // attackStrength for that comes from WeaponAnimation, to have the correct projectile speed
    if (localAttack->type == mwmp::Attack::MELEE || attackingOrSpell)
        localAttack->shouldSend = true;
}

// The attacker hears and sees the hit land through the hit result sent by the victim's owner
// (mwmp/HitResult.cpp), not by a replay of its own: one result per hit, with the damage after armor and its armor piece.
bool mwmp::CombatSync::redirectHitToVictimOwner(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim, float damage,
    const osg::Vec3f& hitPosition, bool successful, MWMechanics::DamageSourceType sourceType, bool isHealth)
{
    if (victim.isEmpty() || victim == MWMechanics::getPlayer())
        return false;
    if (!mwmp::PlayerRegistry::isDedicatedPlayer(victim) && !mwmp::Main::get().getCellController()->isDedicatedActor(victim))
        return false;

    CrimeSync::onHitCopy(attacker, victim, sourceType); // assault, on the client of the player who hits
    rememberHitOnPlayer(attacker, victim);

    mwmp::Attack* localAttack = getLocalAttack(attacker);
    // A copy attacking a copy: the hit is computed by the attacker's owner, nothing to send from here
    if (localAttack == nullptr)
        return true;
    // Missed melee strike: already sent by Npc/Creature::hit
    if (!successful && sourceType != MWMechanics::DamageSourceType::Ranged)
        return true;

    localAttack->pressed = false;
    localAttack->isHit = true;
    localAttack->success = successful;
    localAttack->damage = successful ? damage : 0.f;
    localAttack->knockdown = false; // decided by the victim's Lua (applyStagger)
    localAttack->hitPosition = ActorSync::getPositionFromVector(hitPosition); // Impact point at the victim
    assignAttackTarget(localAttack, victim);
    localAttack->shouldSend = true;
    // The local player's hit leaves now, not at the next frame's network update
    if (attacker == MWMechanics::getPlayer())
        mwmp::Main::get().getLocalPlayer()->updateAttackOrCast();

    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Hit on %s redirected to its owner: success %s, raw damage %f",
        std::string(victim.getClass().getName(victim)).c_str(), successful ? "true" : "false", localAttack->damage);

    mwmp::ObjectList* objectList = mwmp::Main::get().getNetworking()->getObjectList();
    objectList->reset();
    objectList->packetOrigin = mwmp::CLIENT_GAMEPLAY;
    objectList->addObjectHit(victim, attacker, *localAttack);
    objectList->sendObjectHit();

    mwmp::HitResult::predict(attacker, victim, successful, damage, isHealth, sourceType); // Sure hit sound only
    return true;
}

void mwmp::CombatSync::assignAttackTarget(Attack* attack, const MWWorld::Ptr& target)
{
    if (target == MWMechanics::getPlayer())
    {
        attack->target.isPlayer = true;
        attack->target.guid = mwmp::Main::get().getLocalPlayer()->guid;
    }
    else if (mwmp::PlayerRegistry::isDedicatedPlayer(target))
    {
        attack->target.isPlayer = true;
        attack->target.guid = mwmp::PlayerRegistry::getPlayer(target)->guid;
    }
    else
    {
        MWWorld::CellRef *targetRef = &target.getCellRef();

        attack->target.isPlayer = false;
        attack->target.refId = targetRef->getRefId().getRefIdString();
        attack->target.refNum = targetRef->getMpRefNum();
        attack->target.mpNum = targetRef->getMpNum();
    }
}

void mwmp::CombatSync::resetAttack(Attack* attack)
{
    attack->isHit = false;
    attack->success = false;
    attack->knockdown = false;
    attack->block = false;
    attack->damage = 0.f;
    attack->applyWeaponEnchantment = false;
    attack->applyAmmoEnchantment = false;
    attack->hitPosition.pos[0] = attack->hitPosition.pos[1] = attack->hitPosition.pos[2] = 0;
    attack->target.isPlayer = false;
    attack->target.guid = RakNet::RakNetGUID();
    attack->target.refId.clear();
    attack->target.refNum = 0;
    attack->target.mpNum = 0;
}

bool mwmp::CombatSync::isTeamMember(const MWWorld::Ptr& playerChecked, const MWWorld::Ptr& playerWithTeam)
{
    bool isTeamMember = false;
    bool playerCheckedIsLocal = playerChecked == MWMechanics::getPlayer();
    bool playerCheckedIsDedicated = !playerCheckedIsLocal ? mwmp::PlayerRegistry::isDedicatedPlayer(playerChecked) : false;
    bool playerWithTeamIsLocal = !playerCheckedIsLocal ? playerWithTeam == MWMechanics::getPlayer() : false;
    bool playerWithTeamIsDedicated = !playerWithTeamIsLocal ? mwmp::PlayerRegistry::isDedicatedPlayer(playerWithTeam) : false;

    if (playerCheckedIsLocal || playerCheckedIsDedicated)
    {
        if (playerWithTeamIsLocal || playerWithTeamIsDedicated)
        {
            RakNet::RakNetGUID playerCheckedGuid;

            if (playerCheckedIsLocal)
                playerCheckedGuid = mwmp::Main::get().getLocalPlayer()->guid;
            else
                playerCheckedGuid = PlayerRegistry::getPlayer(playerChecked)->guid;

            if (playerWithTeamIsLocal)
                isTeamMember = Utils::vectorContains(mwmp::Main::get().getLocalPlayer()->alliedPlayers, playerCheckedGuid);
            else
                isTeamMember = Utils::vectorContains(PlayerRegistry::getPlayer(playerWithTeam)->alliedPlayers, playerCheckedGuid);
        }
    }

    return isTeamMember;
}

namespace
{
    bool isAnyPlayer(const MWWorld::Ptr& ptr)
    {
        return !ptr.isEmpty() && (ptr == MWMechanics::getPlayer() || mwmp::PlayerRegistry::isDedicatedPlayer(ptr));
    }

    bool areAllied(const MWWorld::Ptr& player, const MWWorld::Ptr& other)
    {
        return mwmp::CombatSync::isTeamMember(player, other) || mwmp::CombatSync::isTeamMember(other, player);
    }

    void makePeace(const MWWorld::Ptr& player, const MWWorld::Ptr& other)
    {
        std::set<MWWorld::Ptr> followers;
        MWBase::Environment::get().getMechanicsManager()->getActorsFollowing(player, followers);
        std::set<MWWorld::Ptr> others;
        MWBase::Environment::get().getMechanicsManager()->getActorsFollowing(other, others);
        others.insert(other);
        const std::vector<MWWorld::Ptr> targets(others.begin(), others.end());

        followers.insert(player);
        for (const MWWorld::Ptr& actor : followers)
        {
            MWMechanics::CreatureStats& stats = actor.getClass().getCreatureStats(actor);
            const bool wasInCombat = stats.getAiSequence().isInCombat();
            stats.getAiSequence().stopCombat(targets);
            // The copies do not always know whom the actor follows: the authority tells them that its fight is over
            if (wasInCombat && !stats.getAiSequence().isInCombat()
                && mwmp::Main::get().getCellController()->isLocalActor(actor))
                mwmp::AiSync::sendStopCombat(actor, true);
            const ESM::RefNum hit = stats.getHitAttemptActor();
            for (const MWWorld::Ptr& target : targets)
                if (hit.isSet() && target.getCellRef().getRefNum() == hit)
                    stats.setHitAttemptActor({});
        }
    }
}

void mwmp::CombatSync::forgetHitsBetweenAllies()
{
    if (!mwmp::Main::get().getLocalPlayer()->isLoggedIn())
        return;
    std::vector<MWWorld::Ptr> players{ MWMechanics::getPlayer() };
    for (const auto& [guid, dedicated] : PlayerRegistry::getPlayers())
        if (dedicated != nullptr && !dedicated->getPtr().isEmpty() && dedicated->getPtr().isInCell())
            players.push_back(dedicated->getPtr());

    for (const MWWorld::Ptr& player : players)
        for (const MWWorld::Ptr& other : players)
            if (player != other && areAllied(player, other))
                makePeace(player, other);
}

bool mwmp::CombatSync::isForgivenHit(const MWWorld::Ptr& actor, const MWWorld::Ptr& ally, const MWWorld::Ptr& target)
{
    if (!isAnyPlayer(ally) || !isAnyPlayer(target))
        return false;
    if (areAllied(ally, target))
        return true;
    for (const auto& package : actor.getClass().getCreatureStats(actor).getAiSequence())
    {
        if (!package->sideWithTarget())
            continue;
        const MWWorld::Ptr master = package->getTarget();
        return isAnyPlayer(master) && (master == target || areAllied(master, target));
    }
    return false;
}

bool mwmp::CombatSync::isPvpBlocked(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim)
{
    if (attacker.isEmpty() || victim.isEmpty() || attacker == victim)
        return false;
    const MWWorld::Ptr localPlayer = MWMechanics::getPlayer();
    const auto isPlayer = [&](const MWWorld::Ptr& ptr) { return ptr == localPlayer || PlayerRegistry::isDedicatedPlayer(ptr); };
    if (!isPlayer(attacker) || !isPlayer(victim))
        return false;
    if (!GameSettingsSync::getCoopSetting(GameSettingsSync::SETTING_ALLOW_PVP, true))
        return true;
    const bool sameTeam = isTeamMember(victim, attacker) || isTeamMember(attacker, victim);
    return sameTeam && !GameSettingsSync::getCoopSetting(GameSettingsSync::SETTING_ALLOW_PVP_IN_TEAM, true);
}

bool mwmp::CombatSync::removePvpBlockedEffects(const MWWorld::Ptr& target, MWMechanics::ActiveSpells::ActiveSpellParams& params)
{
    const MWWorld::Ptr caster = MWBase::Environment::get().getWorldModel()->getPtr(params.getCaster());
    if (!isPvpBlocked(caster, target))
        return true;
    const auto& store = MWBase::Environment::get().getESMStore()->get<ESM::MagicEffect>();
    auto& effects = params.getEffects();
    const std::size_t before = effects.size();
    effects.erase(std::remove_if(effects.begin(), effects.end(), [&](const MWMechanics::ActiveSpells::ActiveEffect& effect) {
        const ESM::MagicEffect* magicEffect = store.search(effect.mEffectId);
        return magicEffect != nullptr && (magicEffect->mData.mFlags & ESM::MagicEffect::Harmful);
    }), effects.end());
    if (effects.size() != before)
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Ignored %d harmful effect(s) of %s: PvP not allowed by the server",
            (int)(before - effects.size()), params.getSourceSpellId().toDebugString().c_str());
    return !effects.empty();
}

// The attacker aims at a copy that can be late: the victim may have been resurrected, teleported or gone through
// a door while the hit travelled. Only the victim's owner knows where it is. True when a victim simulated here is not in
// the attacker's cell (any cell of the same exterior), or is far from the impact point.
static bool isVictimOutOfReach(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim, const osg::Vec3f& hitPosition)
{
    if (victim.isEmpty()
        || (victim != MWMechanics::getPlayer() && !mwmp::Main::get().getCellController()->isLocalActor(victim)))
        return false;

    // The impact point is on the victim's body (about 130 units high), and a legitimate victim has moved since: 1024
    // units (about 15 m) cover the fastest normal run (550 units/s) for more than 1.5 s of delay. Resurrections and
    // teleports go much further.
    constexpr float maxDistance = 1024.f;

    const MWWorld::Cell& attackerCell = *attacker.getCell()->getCell();
    const MWWorld::Cell& victimCell = *victim.getCell()->getCell();
    const bool sameSpace = attacker.getCell() == victim.getCell()
        || (attackerCell.isExterior() && victimCell.isExterior()
            && attackerCell.getWorldSpace() == victimCell.getWorldSpace());
    const float distance = (victim.getRefData().getPosition().asVec3() - hitPosition).length();

    if (sameSpace && distance <= maxDistance)
        return false;

    LOG_APPEND(TimedLog::LOG_INFO, "- hit ignored: victim out of reach (%s cell, %f units from the impact point)",
        sameSpace ? "same" : "other", distance);
    return true;
}

void mwmp::CombatSync::processAttack(Attack attack, const MWWorld::Ptr& attacker)
{
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Processing attack from %s of type %i (%s), pressed %s, success %s, block %s, damage %f",
        std::string(attacker.getClass().getName(attacker)).c_str(), attack.type, attack.attackAnimation.c_str(),
        attack.pressed ? "true" : "false", attack.success ? "true" : "false", attack.block ? "true" : "false",
        attack.damage);

    LOG_APPEND(TimedLog::LOG_VERBOSE, "- pressed: %s", attack.pressed ? "true" : "false");

    if (!attack.pressed)
    {
        LOG_APPEND(TimedLog::LOG_VERBOSE, "- success: %s", attack.success ? "true" : "false");

        if (attack.success)
            LOG_APPEND(TimedLog::LOG_VERBOSE, "- damage: %f", attack.damage);
    }
    else
    {
        if (attack.type == attack.MELEE)
            LOG_APPEND(TimedLog::LOG_VERBOSE, "- animation: %s", attack.attackAnimation.c_str());
    }

    // A copied actor's melee press is held by DedicatedActor::receiveAttackPress (called by Cell::readAttack)
    // and a remote player's bow by DedicatedPlayer::receiveRangedAttack
    if (attack.type == attack.RANGED && mwmp::PlayerRegistry::isDedicatedPlayer(attacker))
        mwmp::PlayerRegistry::getPlayer(attacker)->receiveRangedAttack(attack);
    else if (attack.type != attack.MELEE || !mwmp::Main::get().getCellController()->isDedicatedActor(attacker))
        MWBase::Environment::get().getMechanicsManager()->setAttackingOrSpell(attacker, attack.pressed);

    const MWWorld::Ptr victim = ActorSync::getTargetActorPtr(attack.target);

    // Hit of a player on a player forbidden by the server's settings: neither damage nor enchantment
    if (attack.isHit && isPvpBlocked(attacker, victim))
    {
        LOG_APPEND(TimedLog::LOG_INFO, "- hit ignored: PvP not allowed by the server for these players");
        return;
    }

    // Neither damage nor enchantment for a victim that is no longer where the attacker saw it
    if (attack.isHit && isVictimOutOfReach(attacker, victim, attack.hitPosition.asVec3()))
        return;

    if (attack.isHit)
    {
        bool isRanged = attack.type == attack.RANGED;

        MWWorld::Ptr weaponPtr;
        MWWorld::Ptr ammoPtr;

        bool usedTempRangedWeapon = false;
        bool usedTempRangedAmmo = false;

        // Get the attacker's current weapon
        //
        // Note: if using hand-to-hand, the weapon is equal to inv.end()
        if (attacker.getClass().hasInventoryStore(attacker))
        {
            MWWorld::InventoryStore &inventoryStore = attacker.getClass().getInventoryStore(attacker);
            MWWorld::ContainerStoreIterator weaponSlot = inventoryStore.getSlot(
                MWWorld::InventoryStore::Slot_CarriedRight);

            weaponPtr = weaponSlot != inventoryStore.end() ? *weaponSlot : MWWorld::Ptr();

            // Is the currently selected weapon different from the one recorded for this ranged attack?
            // If so, try to find the correct one in the attacker's inventory and use it here. If it
            // no longer exists, add it back temporarily.
            if (isRanged)
            {
                if (weaponPtr.isEmpty() || !Misc::StringUtils::ciEqual(mwmp::netId(weaponPtr.getCellRef().getRefId()), attack.rangedWeaponId))
                {
                    weaponPtr = inventoryStore.search(ESM::RefId::stringRefId(attack.rangedWeaponId));

                    if (weaponPtr.isEmpty())
                    {
                        weaponPtr = *attacker.getClass().getContainerStore(attacker).add(ESM::RefId::stringRefId(attack.rangedWeaponId), 1);
                        usedTempRangedWeapon = true;
                    }
                }

                if (!attack.rangedAmmoId.empty())
                {
                    MWWorld::ContainerStoreIterator ammoSlot = inventoryStore.getSlot(
                        MWWorld::InventoryStore::Slot_Ammunition);
                    ammoPtr = ammoSlot != inventoryStore.end() ? *ammoSlot : MWWorld::Ptr();

                    if (ammoPtr.isEmpty() || !Misc::StringUtils::ciEqual(mwmp::netId(ammoPtr.getCellRef().getRefId()), attack.rangedAmmoId))
                    {
                        ammoPtr = inventoryStore.search(ESM::RefId::stringRefId(attack.rangedAmmoId));

                        if (ammoPtr.isEmpty())
                        {
                            ammoPtr = *attacker.getClass().getContainerStore(attacker).add(ESM::RefId::stringRefId(attack.rangedAmmoId), 1);
                            usedTempRangedAmmo = true;
                        }
                    }
                }
            }

            if (!weaponPtr.isEmpty() && weaponPtr.getType() != ESM::Weapon::sRecordId)
                weaponPtr = MWWorld::Ptr();
        }

        if (!weaponPtr.isEmpty())
        {
            LOG_APPEND(TimedLog::LOG_VERBOSE, "- weapon: %s\n- isRanged: %s\n- applyWeaponEnchantment: %s\n- applyAmmoEnchantment: %s",
                weaponPtr.getCellRef().getRefId().toDebugString().c_str(), isRanged ? "true" : "false", attack.applyWeaponEnchantment ? "true" : "false",
                attack.applyAmmoEnchantment ? "true" : "false");

            if (attack.applyWeaponEnchantment)
            {
                MWMechanics::CastSpell cast(attacker, victim, isRanged);
                cast.mHitPosition = attack.hitPosition.asVec3();
                cast.cast(weaponPtr, false);
            }

            if (isRanged && !ammoPtr.isEmpty() && attack.applyAmmoEnchantment)
            {
                MWMechanics::CastSpell cast(attacker, victim, isRanged);
                cast.mHitPosition = attack.hitPosition.asVec3();
                cast.cast(ammoPtr, false);
            }
        }

        if (!victim.isEmpty())
        {
            bool isHealthDamage = true;

            if (weaponPtr.isEmpty())
            {
                if (attacker.getClass().isBipedal(attacker))
                {
                    MWMechanics::CreatureStats &victimStats = victim.getClass().getCreatureStats(victim);
                    isHealthDamage = victimStats.isParalyzed() || victimStats.getKnockedDown();
                }
            }

            bool blocked = false;
            if (!isRanged)
                blocked = MWMechanics::blockMeleeAttack(attacker, victim, weaponPtr, attack.damage, 1);

            const MWMechanics::DamageSourceType sourceType = isRanged
                ? MWMechanics::DamageSourceType::Ranged
                : MWMechanics::DamageSourceType::Melee;
            // A victim simulated here gets the raw hit through its Lua combat scripts
            // (armor, difficulty, stagger, sound, blood, mods' handlers), as in OpenMW; a copy only learns who hit it
            if (victim == MWMechanics::getPlayer() || mwmp::Main::get().getCellController()->isLocalActor(victim))
            {
                int attackType = ESM::Weapon::AT_Chop;
                if (Misc::StringUtils::ciFind(attack.attackAnimation, "slash") != std::string_view::npos)
                    attackType = ESM::Weapon::AT_Slash;
                else if (Misc::StringUtils::ciFind(attack.attackAnimation, "thrust") != std::string_view::npos)
                    attackType = ESM::Weapon::AT_Thrust;
                LOG_APPEND(TimedLog::LOG_INFO, "- hit handled by the victim's Lua combat scripts");
                MWBase::Environment::get().getLuaManager()->onHit(attacker, victim, weaponPtr, ammoPtr, attackType,
                    attack.attackStrength, attack.attackStrength, attack.damage, isHealthDamage,
                    attack.hitPosition.asVec3(), attack.success, sourceType);
            }
            else
            {
                // No damage: the raw one is before armor, and could kill or voice the copy on its own. Its stats, death and
                // voice come from its owner
                victim.getClass().onHit(victim, {},
                    weaponPtr.isEmpty() ? ESM::RefId{} : weaponPtr.getCellRef().getRefId(), attacker, attack.success,
                    sourceType);
                // Sounds, blood and reaction come with the hit result sent by the victim's owner
            }
        }

        // Remove temporary items that may have been added above for ranged attacks
        if (isRanged && attacker.getClass().hasInventoryStore(attacker))
        {
            MWWorld::InventoryStore &inventoryStore = attacker.getClass().getInventoryStore(attacker);

            if (usedTempRangedWeapon)
                inventoryStore.remove(weaponPtr, 1);
            
            if (usedTempRangedAmmo)
                inventoryStore.remove(ammoPtr, 1);
        }
    }
}
